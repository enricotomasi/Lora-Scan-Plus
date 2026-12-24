#pragma once

#include <Arduino.h>

namespace Board {
constexpr uint8_t Prg = 0;
constexpr uint8_t Vext = 36;  // Attivo basso
constexpr uint8_t OledSda = 17;
constexpr uint8_t OledScl = 18;
constexpr uint8_t OledReset = 21;
constexpr uint8_t OledAddress = 0x3C;
constexpr uint8_t PacketLed = 35;  // LED bianco V3, attivo alto.
constexpr uint8_t BatteryRead = 1;
constexpr uint8_t BatteryEnable = 37;
constexpr float BatteryDivider = 4.9f;
constexpr uint8_t RadioCs = 8;
constexpr uint8_t RadioSck = 9;
constexpr uint8_t RadioMosi = 10;
constexpr uint8_t RadioMiso = 11;
constexpr uint8_t RadioReset = 12;
constexpr uint8_t RadioBusy = 13;
constexpr uint8_t RadioDio1 = 14;
constexpr float TcxoVolts = 1.8f;
}

namespace Config {
constexpr uint32_t DebounceMs = 30;
constexpr uint32_t WakeDebounceMs = 8;
constexpr uint32_t LongPressMs = 700;
constexpr uint32_t ScanDwellMs = 8000;
constexpr uint32_t ScanNoticeMs = 3000;
constexpr uint32_t AutoMinimumMs = 15000;
constexpr uint32_t AutoSilenceMs = 60000;
constexpr uint32_t AutoMaximumMs = 180000;
constexpr uint32_t AutoBonusStepMs = 5000;
constexpr uint8_t AutoMaxScore = 3;
static_assert(AutoMinimumMs + AutoMaxScore * AutoBonusStepMs <= AutoMaximumMs,
              "Il tempo di esplorazione AUTO deve rientrare nella permanenza massima");

constexpr size_t SpectrumBins = 28;
constexpr float SpectrumStartMHz = 863.0f;
constexpr float SpectrumBinMHz = 0.250f;
constexpr uint32_t SpectrumSettleMs = 8;
constexpr uint32_t SpectrumSampleMs = 5;
constexpr uint32_t SpectrumDwellMs = 35;
constexpr int16_t SpectrumMinDbm = -120;
constexpr int16_t SpectrumMaxDbm = -50;

constexpr uint32_t DisplayFrameMs = 120;
constexpr uint32_t OledTimeoutMs = 60000;  // 0 mantiene il display acceso.
constexpr uint32_t PacketLedMs = 500;
constexpr uint32_t PacketWakeMs = 10000;
constexpr uint32_t BatteryIntervalMs = 10000;
constexpr uint32_t BatterySettleMs = 12;
constexpr uint16_t BatteryEmptyMv = 3300;
constexpr uint16_t BatteryFullMv = 4200;

constexpr size_t CsvReserveBytes = 16 * 1024;
constexpr char ApSsid[] = "LoRaScanPlus";
constexpr char ApPassword[] = "password.001";
}
