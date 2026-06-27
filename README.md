# BDShot150 — STM32F103 Motor Kontrol Projesi

Tek hat üzerinden **Bidirectional DShot150** protokolü ile ESC haberleşmesi ve telemetri decode işlemini gerçekleştiren STM32F103 (Blue Pill) firmware projesi.

---

## İçindekiler

- [Proje Hakkında](#proje-hakkında)
- [Donanım](#donanım)
- [Protokol Özeti](#protokol-özeti)
- [BDShot Kütüphanesi](#bdshot-kütüphanesi)
- [Kurulum ve Derleme](#kurulum-ve-derleme)
- [Kullanım](#kullanım)
- [Dosya Yapısı](#dosya-yapısı)
- [Lisans](#lisans)

---

## Proje Hakkında

Bu proje, **tek bir sinyal hattı** üzerinden hem motor komutunu gönderen hem de ESC'den eRPM telemetrisini geri okuyan bir half-duplex haberleşme sistemi uygular.

**Özellikler:**

- ✅ DShot150 TX — TIM1 + DMA ile doğrudan PWM üretimi (HAL overhead yok)
- ✅ BDShot RX — DMA Input Capture ile kenar zaman damgası toplama
- ✅ GCR / 4b5b Decode — 21-bit ESC cevabını adım adım çözme
- ✅ CRC doğrulama — bozuk paketleri tespit etme
- ✅ eRPM → RPM dönüşümü
- ✅ IRQ'dan bağımsız polling decode — işlemciyi gereksiz yormaz

---

## Donanım

| Bileşen | Detay |
|---|---|
| MCU | STM32F103C8T6 (Blue Pill) |
| Saat | 72 MHz (HSE 8 MHz × PLL×9) |
| Motor / ESC | BLHeli_32 veya AM32 uyumlu BDShot ESC |
| Sinyal Pini | PA8 — TIM1 CH1 (TX ve RX için aynı pin) |
| DMA | DMA1 Kanal 2 — TX ve RX için paylaşımlı |

**Pin Bağlantısı:**

```
STM32F103 PA8 ←→ ESC Sinyal Hattı
```

> ⚠️ BDShot modunda ESC sinyali **inverted** (idle HIGH) çalışır. ESC firmware'inizin BDShot / bidirectional DSHOT modunu desteklediğinden emin olun.

---

## Protokol Özeti

### TX (STM32 → ESC)

```
┌─────────────────────────────────────────────────────┐
│  DShot150 Paketi — 16 bit, ~106 µs toplam süre      │
│                                                      │
│  [  11-bit Throttle  | T | 4-bit CRC ]               │
│                        ↑                             │
│                  Telemetri biti (1=ESC cevap ver)    │
│                                                      │
│  0 biti = 180/480 tick   (~375 µs duty)              │
│  1 biti = 300/480 tick   (~625 µs duty)              │
└─────────────────────────────────────────────────────┘
```

### RX (ESC → STM32)

```
┌─────────────────────────────────────────────────────┐
│  BDShot Telemetri Cevabı — 21 bit GCR / 4b5b        │
│                                                      │
│  [start=0] [20 bit GCR → 4×5bit nibble → 16 bit]    │
│                                                      │
│  16-bit telemetri formatı:                           │
│  [ eee | mmmmmmmmm | cccc ]                          │
│    ↑          ↑        ↑                             │
│  3-bit     9-bit    4-bit                            │
│  üs(exp) taban(man)  CRC                             │
│                                                      │
│  eRPM = mantissa × 2^exponent                        │
└─────────────────────────────────────────────────────┘
```

### 4b5b (GCR) Decode Tablosu

| GCR (5-bit) | Veri (4-bit) | GCR (5-bit) | Veri (4-bit) |
|:-----------:|:------------:|:-----------:|:------------:|
| 0x09        | 0x9          | 0x19        | 0x0          |
| 0x0A        | 0xA          | 0x1A        | 0x8          |
| 0x0B        | 0xB          | 0x1B        | 0x1          |
| 0x0D        | 0xD          | 0x1D        | 0x4          |
| 0x0E        | 0xE          | 0x1E        | 0xC          |
| 0x0F        | 0xF          | 0x12        | 0x2          |
| 0x05        | 0x5          | 0x13        | 0x3          |
| 0x06        | 0x6          | 0x15        | 0x5          |
| 0x07        | 0x7          | 0x16        | 0x6          |

---

## BDShot Kütüphanesi

Tüm protokol kodu `Core/Src/bdshot.c` ve `Core/Inc/bdshot.h` dosyalarında toplanmıştır.

### API

```c
#include "bdshot.h"

/* TX — Paket oluşturma */
uint16_t bdshot_create_packet(uint16_t throttle, uint8_t telemetry);
void     bdshot_prepare_dma_buffer(uint16_t packet, uint16_t *buf);

/* RX — Polling tabanlı decode (IRQ'dan bağımsız) */
int32_t  bdshot_decode_erpm(const uint16_t *edges, int edge_count);
```

### Decode Akışı

```
rx_dma_buffer[] (Input Capture timestamp'leri)
        │
        ▼  [1] decode_edges_to_gcr_bits()
   21-bit GCR bitstream
        │
        ▼  [2] decode_gcr_to_telemetry()
   16-bit telemetri  (4b5b lookup)
        │
        ▼  [3] telemetry_to_erpm()
   eRPM değeri  (CRC doğrulama + exp/mantissa)
```

### Dönüş Değerleri

| Değer | Anlam |
|---|---|
| `>= 0` | Geçerli eRPM (elektriksel RPM) |
| `0` | Motor durmuş |
| `-1` | Hata: yetersiz kenar, CRC yanlış veya geçersiz GCR kodu |

---

## Kurulum ve Derleme

### Gereksinimler

- `arm-none-eabi-gcc` toolchain
- `make`
- `st-flash` (flashing için)

### Derleme

```bash
# Projeyi derle
cd dshot_150
make -j4

# STM32'ye yükle (ST-Link gerekli)
make flash
```

### Temizlik

```bash
make clean
```

---

## Kullanım

```c
#include "bdshot.h"

// Global bufferlar
uint16_t dshot_buffer[18];
uint16_t rx_dma_buffer[32];
volatile int32_t erpm_result = -1;

// --- TX: Paket gönder (telemetri biti = 1 → ESC cevap verecek) ---
uint16_t pkt = bdshot_create_packet(1048, 1);
bdshot_prepare_dma_buffer(pkt, dshot_buffer);
// ... DMA + TIM1 başlat

// IRQ handler otomatik olarak pini RX moduna geçirir
// ve rx_dma_buffer'ı doldurmaya başlar.

// --- RX: İstediğinde decode et, IRQ beklemene gerek yok ---
HAL_Delay(1); // ESC'nin cevap vermesi için bekle

int edge_count = 32 - (int)DMA1_Channel2->CNDTR;
if (edge_count >= 2) {
    erpm_result = bdshot_decode_erpm(rx_dma_buffer, edge_count);
}

// Gerçek RPM (14 kutuplu motor için):
if (erpm_result >= 0) {
    int32_t rpm = erpm_result / 7; // kutup_sayisi / 2 = 14 / 2 = 7
}
```

---

## Dosya Yapısı

```
dshot_150/
├── Core/
│   ├── Inc/
│   │   ├── bdshot.h          ← BDShot kütüphanesi API
│   │   └── main.h
│   └── Src/
│       ├── bdshot.c          ← BDShot kütüphanesi implementasyon
│       ├── main.c            ← Ana uygulama döngüsü
│       └── stm32f1xx_it.c    ← IRQ handler (TX→RX geçişi)
├── Drivers/
│   ├── CMSIS/
│   └── STM32F1xx_HAL_Driver/
├── Makefile
└── README.md
```

---

## Lisans

Bu proje [MIT Lisansı](LICENSE) ile lisanslanmıştır.
