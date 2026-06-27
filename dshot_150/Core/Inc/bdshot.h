/**
 * @file    bdshot.h
 * @brief   Bidirectional DShot (BDShot) kütüphanesi
 *
 * DShot150 protokolü için:
 *   - TX: Throttle paketi oluşturma ve DMA buffer hazırlama
 *   - RX: ESC'den gelen 4b5b (GCR) kodlu telemetriyi çözüp eRPM'e çevirme
 *
 * Kullanım:
 *   1. Paketi gönder: create_dshot_packet() + prepare_dma_buffer()
 *   2. ESC cevap verdikten sonra istediğin anda çağır:
 *        int edge_count = 32 - (int)DMA1_Channel2->CNDTR;
 *        int32_t erpm  = bdshot_decode_erpm(rx_dma_buffer, edge_count);
 *
 * Dönüş değerleri (bdshot_decode_erpm):
 *    >= 0  : Geçerli eRPM (elektriksel RPM)
 *    == 0  : Motor durmuş
 *    == -1 : Hata (yetersiz kenar, CRC yanlış veya geçersiz GCR kodu)
 *
 * Gerçek RPM: rpm = erpm / (motor_kutup_sayisi / 2)
 */

#ifndef BDSHOT_H
#define BDSHOT_H

#include <stdint.h>

/* --------------------------------------------------------------------------
 * Zamanlama sabitleri
 * DShot150 @ 72 MHz: 1 bit = 72_000_000 / 150_000 = 480 timer tick
 * -------------------------------------------------------------------------- */
#define DSHOT_BIT_TICKS      480u
#define DSHOT_BIT_TICKS_MIN  (DSHOT_BIT_TICKS / 2u)       /* 240  */
#define DSHOT_BIT_TICKS_MAX  (DSHOT_BIT_TICKS * 3u / 2u)  /* 720  */

/* --------------------------------------------------------------------------
 * TX — Paket oluşturma
 * -------------------------------------------------------------------------- */

/**
 * @brief  DShot paketi oluşturur (throttle + telemetri biti + CRC).
 * @param  throttle  Gaz değeri (0–2047)
 * @param  telemetry Telemetri isteği (1 = ESC cevap göndersin)
 * @return 16-bit DShot paketi
 */
uint16_t bdshot_create_packet(uint16_t throttle, uint8_t telemetry);

/**
 * @brief  16-bit paketi DMA PWM dizisine (180 / 300 tick) dönüştürür.
 * @param  packet   bdshot_create_packet() çıktısı
 * @param  buf      Hedef DMA tamponu (en az 18 eleman)
 */
void bdshot_prepare_dma_buffer(uint16_t packet, uint16_t *buf);

/* --------------------------------------------------------------------------
 * RX — Telemetri decode
 * -------------------------------------------------------------------------- */

/**
 * @brief  Input Capture kenar zaman damgalarından eRPM hesaplar.
 *
 * ESC'nin 4b5b (GCR) kodlu cevabını adım adım çözer:
 *   1. Kenar süreleri → 21-bit GCR bitstream
 *   2. 4×5bit GCR nibble → 16-bit telemetri (4b5b tablosu)
 *   3. CRC doğrulama + [eee|mmmmmmmmm|cccc] → eRPM = mantissa << exponent
 *
 * @param  edges       rx_dma_buffer dizisi (Input Capture değerleri)
 * @param  edge_count  Yakalanan kenar sayısı (32 - DMA1_Channel2->CNDTR)
 * @return eRPM değeri (>= 0), motor durmuşsa 0, hata varsa -1
 */
int32_t bdshot_decode_erpm(const uint16_t *edges, int edge_count);

#endif /* BDSHOT_H */
