/**
 * @file    bdshot.c
 * @brief   Bidirectional DShot (BDShot) kütüphanesi — implementasyon
 *
 * TX: DShot paketi oluşturma ve DMA buffer hazırlama
 * RX: ESC'den gelen GCR (4b5b) kodlu telemetriyi çözüp eRPM'e çevirme
 */

#include "bdshot.h"

/* ==========================================================================
 * İÇ YARDIMCI VERİ: 4b5b (GCR) Decode Tablosu
 *
 * ESC, 16-bit telemetriyi 4 adet 5-bit GCR sembolü ile kodlar (20 bit).
 * Başına 1 start biti eklenerek 21 bit gönderilir.
 *
 * Tablo indeksi: 5-bit GCR kodu (0..31)
 * Tablo değeri : karşılık gelen 4-bit veri nibble
 * 0xFF          : geçersiz / tanımsız kod
 *
 *  GCR  | Veri   GCR  | Veri   GCR  | Veri   GCR  | Veri
 *  0x09 | 0x9   0x0A  | 0xA   0x0B  | 0xB   0x0D  | 0xD
 *  0x0E | 0xE   0x0F  | 0xF   0x12  | 0x2   0x13  | 0x3
 *  0x15 | 0x5   0x16  | 0x6   0x17  | 0x7   0x19  | 0x0
 *  0x1A | 0x8   0x1B  | 0x1   0x1D  | 0x4   0x1E  | 0xC
 * ========================================================================== */
static const uint8_t gcr_4b5b_table[32] = {
    0xFF, 0xFF, 0xFF, 0xFF, /*  0- 3 : geçersiz */
    0xFF, 0xFF, 0xFF, 0xFF, /*  4- 7 : geçersiz */
    0xFF, 0x09, 0x0A, 0x0B, /*  8-11 : 9→0x9, A→0xA, B→0xB */
    0xFF, 0x0D, 0x0E, 0x0F, /* 12-15 : D→0xD, E→0xE, F→0xF */
    0xFF, 0xFF, 0x02, 0x03, /* 16-19 : 18→0x2, 19→0x3 */
    0xFF, 0x05, 0x06, 0x07, /* 20-23 : 21→0x5, 22→0x6, 23→0x7 */
    0xFF, 0x00, 0x08, 0x01, /* 24-27 : 25→0x0, 26→0x8, 27→0x1 */
    0xFF, 0x04, 0x0C, 0xFF, /* 28-31 : 29→0x4, 30→0xC */
};

/* ==========================================================================
 * TX — Paket oluşturma
 * ========================================================================== */

uint16_t bdshot_create_packet(uint16_t throttle, uint8_t telemetry)
{
    /* Gaz değerini 1 bit sola kaydır, en sağa telemetri bitini ekle (12 bit) */
    uint16_t packet = (throttle << 1) | (telemetry & 0x01u);

    /* DShot CRC: nibble XOR zinciri */
    uint16_t crc = (packet ^ (packet >> 4) ^ (packet >> 8)) & 0x0Fu;

    /* 4-bit CRC'yi paketin sonuna ekle → 16-bit final paket */
    return (packet << 4) | crc;
}

void bdshot_prepare_dma_buffer(uint16_t packet, uint16_t *buf)
{
    for (int i = 0; i < 16; i++) {
        /* MSB'ye bak: 1 → uzun darbe (300 tick), 0 → kısa darbe (180 tick) */
        buf[i] = (packet & 0x8000u) ? 300u : 180u;
        packet <<= 1;
    }
    /* Son 2 eleman sıfır: Timer'ı susturur, hattı LOW'a çeker */
    buf[16] = 0;
    buf[17] = 0;
}

/* ==========================================================================
 * RX — Telemetri decode (dahili fonksiyonlar)
 * ========================================================================== */

/**
 * @brief  Input Capture kenar zaman damgalarını 21-bit GCR bitstream'e çevirir.
 *
 * BDShot telemetri sinyali NRZ kodlamalıdır: idle = HIGH, start = LOW.
 * İlk kenar HIGH→LOW geçişidir (start biti = 0).
 * Sonraki her kenar seviyeyi değiştirir; iki kenar arasındaki süre,
 * hattın kaç bit boyunca aynı seviyede kaldığını belirtir.
 *
 * @param  edges      Input Capture tamponu
 * @param  edge_count Yakalanan kenar sayısı
 * @param  out_bits   Çıktı bit dizisi (en az 21 eleman, MSB önce)
 * @return Çözülen bit sayısı (21 olması beklenir), hata durumunda -1
 */
static int decode_edges_to_gcr_bits(const uint16_t *edges, int edge_count,
                                     uint8_t *out_bits)
{
    if (edge_count < 2) return -1;

    int bit_count = 0;
    uint8_t level = 0; /* İlk kenardan sonra hat LOW'da */

    /* İlk kenar (düşen): start biti = 0 */
    out_bits[bit_count++] = 0;

    for (int i = 1; i < edge_count && bit_count < 21; i++) {
        /* İki ardışık kenar arasındaki süre (16-bit timer taşması korumalı) */
        uint32_t duration;
        if (edges[i] >= edges[i - 1]) {
            duration = (uint32_t)(edges[i] - edges[i - 1]);
        } else {
            duration = (uint32_t)(edges[i]) + 0x10000u - (uint32_t)(edges[i - 1]);
        }

        /* Kaç bit sığıyor? (yuvarlama dahil) */
        int num_bits = (int)((duration + DSHOT_BIT_TICKS / 2u) / DSHOT_BIT_TICKS);
        if (num_bits < 1) num_bits = 1;
        if (num_bits > 4) num_bits = 4; /* GCR: arka arkaya en fazla 3 sıfır */

        /* Kenar geçişi → seviyeyi değiştir */
        level ^= 1u;

        /* Bu seviyeyi num_bits kez ekle */
        for (int b = 0; b < num_bits && bit_count < 21; b++) {
            out_bits[bit_count++] = level;
        }
    }

    /* Bitstream 21 bite ulaşmadıysa kalan kısmı idle seviye (HIGH=1) ile doldur */
    while (bit_count < 21) {
        out_bits[bit_count++] = 1;
    }

    return bit_count; /* 21 */
}

/**
 * @brief  21-bit GCR bitstream'den 4b5b decode yaparak 16-bit telemetri çıkarır.
 *
 * @param  bits  decode_edges_to_gcr_bits() çıktısı (21 bit, MSB önce)
 * @return 16-bit telemetri değeri (0..65535), hata durumunda -1
 */
static int32_t decode_gcr_to_telemetry(const uint8_t *bits)
{
    /* Start biti 0 olmalı */
    if (bits[0] != 0) return -1;

    /* bits[1..20] → 20-bit ham değer */
    uint32_t raw20 = 0;
    for (int i = 1; i <= 20; i++) {
        raw20 = (raw20 << 1) | bits[i];
    }

    /* 4 adet 5-bit nibble çıkar (n3 = en yüksek) */
    uint8_t n3 = (uint8_t)((raw20 >> 15) & 0x1Fu);
    uint8_t n2 = (uint8_t)((raw20 >> 10) & 0x1Fu);
    uint8_t n1 = (uint8_t)((raw20 >>  5) & 0x1Fu);
    uint8_t n0 = (uint8_t)((raw20 >>  0) & 0x1Fu);

    /* 4b5b tablosundan karşılık gelen 4-bit veriyi al */
    uint8_t d3 = gcr_4b5b_table[n3];
    uint8_t d2 = gcr_4b5b_table[n2];
    uint8_t d1 = gcr_4b5b_table[n1];
    uint8_t d0 = gcr_4b5b_table[n0];

    /* Herhangi bir nibble geçersizse hata */
    if ((d3 | d2 | d1 | d0) & 0xF0u) return -1; /* 0xFF kontrolü (MSB set) */
    /* Daha kesin kontrol */
    if (d3 == 0xFF || d2 == 0xFF || d1 == 0xFF || d0 == 0xFF) return -1;

    /* 16-bit telemetri değerini birleştir */
    uint16_t telemetry = ((uint16_t)d3 << 12) |
                         ((uint16_t)d2 <<  8) |
                         ((uint16_t)d1 <<  4) |
                         ((uint16_t)d0 <<  0);

    return (int32_t)telemetry;
}

/**
 * @brief  16-bit telemetriyi CRC doğrulayıp eRPM değerine çevirir.
 *
 * Telemetri formatı: [ eee mmmmmmmmm cccc ]
 *   eee        (bit 15-13): 3-bit üs  (exponent)
 *   mmmmmmmmm  (bit 12-4) : 9-bit taban (mantissa)
 *   cccc       (bit  3-0) : 4-bit CRC
 *
 * eRPM = mantissa << exponent
 *
 * @param  telemetry 16-bit ham telemetri
 * @return eRPM değeri (>= 0), CRC hatası varsa -1
 */
static int32_t telemetry_to_erpm(uint16_t telemetry)
{
    /* CRC doğrulama: ESC hesabı = ~(val ^ (val>>4) ^ (val>>8)) & 0xF */
    uint8_t  crc_received = (uint8_t)(telemetry & 0x0Fu);
    uint16_t val          = telemetry >> 4; /* Üst 12 bit */
    uint8_t  crc_calc     = (uint8_t)(~(val ^ (val >> 4) ^ (val >> 8)) & 0x0Fu);

    if (crc_received != crc_calc) return -1;

    uint8_t  exponent = (uint8_t)((telemetry >> 13) & 0x07u); /* 3 bit */
    uint16_t mantissa = (telemetry >> 4) & 0x1FFu;            /* 9 bit */

    if (mantissa == 0u) return 0; /* Motor durmuş */

    return (int32_t)mantissa << exponent;
}

/* ==========================================================================
 * RX — Genel API
 * ========================================================================== */

int32_t bdshot_decode_erpm(const uint16_t *edges, int edge_count)
{
    uint8_t gcr_bits[21];

    /* Adım 1: Kenar zaman damgaları → 21-bit GCR bitstream */
    if (decode_edges_to_gcr_bits(edges, edge_count, gcr_bits) != 21) {
        return -1;
    }

    /* Adım 2: GCR bitstream → 16-bit telemetri (4b5b decode) */
    int32_t telemetry = decode_gcr_to_telemetry(gcr_bits);
    if (telemetry < 0) return -1;

    /* Adım 3: 16-bit telemetri → eRPM (CRC doğrulama dahil) */
    return telemetry_to_erpm((uint16_t)telemetry);
}
