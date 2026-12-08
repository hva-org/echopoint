#pragma once

// 5 V out on the Metalio E-Ink 4 Plus USB-C port, for a USB device such as a
// DAC dongle: the CX25601N charger's OTG boost drives VBUS, and the ANA_SW
// switch (GPIO36) routes the data lines to the USB-OTG controller. Registers
// and the enable order come from the vendor's charger driver
// (CloudZao/Metalio-E-INK4-Plus, MIT, main/boards/common/power/cx25601n/
// cx25601n.cc: cx25601n_enable_otg and hw_init_defaults). The vendor uses the
// boost only on the E-Ink 4; a probe build showed that it powers the Plus's port.
//
// The boost turns charging off. Every register it changes is saved first and
// written back when it ends; recoverAfterReset() ends a boost that a reset or
// crash left on.

#if FREEINK_DEVICE_METALIO_EINK4_PLUS && ECHOPOINT_USB_DAC

#include <I2cBusLock.h>
#include <MetalioEInk4PlusBoard.h>
#include <Wire.h>

#include <cstdint>

namespace echopoint {
namespace metalio_plus_usb {
constexpr uint8_t CHARGER_ADDR = 0x6B;
constexpr uint8_t REG_IOTG_LO = 0x0A;  // IOTG [7:4]
constexpr uint8_t REG_IOTG_HI = 0x0B;  // IOTG [3:0] as bits 7:4 of the code
constexpr uint8_t REG_VOTG_LO = 0x0C;  // VOTG [7:6]
constexpr uint8_t REG_VOTG_HI = 0x0D;  // VOTG [4:0] as bits 6:2 of the code
constexpr uint8_t REG_CTRL1 = 0x16;    // bit 5 EN_CHG, bit 4 HIZ, [1:0] watchdog
constexpr uint8_t REG_CTRL3 = 0x18;    // bit 6 EN_OTG
constexpr uint8_t REG_STATUS1 = 0x1E;  // CHG_STAT [4:3], VBUS_STAT [2:0] (7 = OTG)
constexpr uint8_t REG_FAULT = 0x1F;    // bit 7 set while VBUS is absent; reads 0 once our own boost runs
constexpr uint8_t REG_PART = 0x38;
constexpr uint8_t PART_CODE = 0x02;
constexpr uint8_t EN_CHG = 1u << 5;
constexpr uint8_t HIZ = 1u << 4;
constexpr uint8_t WATCHDOG = 0x03;
constexpr uint8_t EN_OTG = 1u << 6;
// Vendor defaults: 5.04 V (code 63, 80 mV steps), 1 A limit (code 50, 20 mA steps).
constexpr uint8_t VOTG_CODE = 63;
constexpr uint8_t IOTG_CODE = 50;
constexpr uint32_t OTG_ENTRY_MS = 30;  // vendor OTG_ENTRY_DELAY_MS
// VBUS_STAT still reads 0 after OTG_ENTRY_MS on about half the starts (probe
// log) and reaches 7 within 100 ms.
constexpr uint32_t OTG_CONFIRM_MS = 200;

inline bool readReg(const uint8_t reg, uint8_t& value) {
  const freeink::I2cBusLock busLock;
  Wire.beginTransmission(CHARGER_ADDR);
  Wire.write(reg);
  if (Wire.endTransmission(false) != 0) return false;
  if (Wire.requestFrom(CHARGER_ADDR, uint8_t(1), uint8_t(true)) != 1) return false;
  value = Wire.read();
  return true;
}

inline bool writeReg(const uint8_t reg, const uint8_t value) {
  const freeink::I2cBusLock busLock;
  Wire.beginTransmission(CHARGER_ADDR);
  Wire.write(reg);
  Wire.write(value);
  return Wire.endTransmission() == 0;
}

// BQ27220 gauge on the same bus (BoardConfig METALIO_EINK4_PLUS): battery
// voltage (0x08, mV) and current (0x0C, signed mA, negative = discharging).
constexpr uint8_t GAUGE_ADDR = 0x55;
constexpr uint8_t GAUGE_CURRENT = 0x0C;
// Probe log: -79 to -180 mA with the screen on, with the boost off and on, so
// anything above a few mA is a charger or a PC pushing current in.
constexpr int16_t CHARGING_MA = 10;
inline bool readGauge(const uint8_t reg, int16_t& value) {
  const freeink::I2cBusLock busLock;
  Wire.beginTransmission(GAUGE_ADDR);
  Wire.write(reg);
  if (Wire.endTransmission(false) != 0) return false;
  if (Wire.requestFrom(GAUGE_ADDR, uint8_t(2), uint8_t(true)) != 2) return false;
  const uint8_t lo = Wire.read();
  const uint8_t hi = Wire.read();
  value = static_cast<int16_t>(lo | hi << 8);
  return true;
}

// The registers boostOn() changes, as they were before.
struct ChargerState {
  uint8_t iotgLo = 0, iotgHi = 0, votgLo = 0, votgHi = 0, ctrl1 = 0, ctrl3 = 0;
  bool saved = false;
};

// Raw 0x16, 0x18, 0x1E and 0x1F; false when a read fails.
inline bool readStatus(uint8_t& ctrl1, uint8_t& ctrl3, uint8_t& status1, uint8_t& fault) {
  if (!freeink::metalioplus::ensureBooted()) return false;
  return readReg(REG_CTRL1, ctrl1) && readReg(REG_CTRL3, ctrl3) && readReg(REG_STATUS1, status1) &&
         readReg(REG_FAULT, fault);
}

// Saves the registers, then the vendor's order: charging off, HIZ off,
// VOTG, IOTG, EN_OTG, 30 ms. The charger watchdog is also turned off (the
// vendor's init does that), so a register reset cannot drop the boost.
inline bool boostOn(ChargerState& saved) {
  if (!freeink::metalioplus::ensureBooted()) return false;
  ChargerState s;
  if (!readReg(REG_IOTG_LO, s.iotgLo) || !readReg(REG_IOTG_HI, s.iotgHi) || !readReg(REG_VOTG_LO, s.votgLo) ||
      !readReg(REG_VOTG_HI, s.votgHi) || !readReg(REG_CTRL1, s.ctrl1) || !readReg(REG_CTRL3, s.ctrl3)) {
    return false;
  }
  s.saved = true;
  saved = s;
  const uint8_t ctrl1 = s.ctrl1 & ~(EN_CHG | HIZ | WATCHDOG);
  const uint8_t votgLo = (s.votgLo & ~0xC0) | ((VOTG_CODE & 0x03) << 6);
  const uint8_t votgHi = (s.votgHi & ~0x1F) | ((VOTG_CODE >> 2) & 0x1F);
  const uint8_t iotgLo = (s.iotgLo & ~0xF0) | ((IOTG_CODE & 0x0F) << 4);
  const uint8_t iotgHi = (s.iotgHi & ~0x0F) | ((IOTG_CODE >> 4) & 0x0F);
  if (!writeReg(REG_CTRL1, ctrl1) || !writeReg(REG_VOTG_LO, votgLo) || !writeReg(REG_VOTG_HI, votgHi) ||
      !writeReg(REG_IOTG_LO, iotgLo) || !writeReg(REG_IOTG_HI, iotgHi) ||
      !writeReg(REG_CTRL3, static_cast<uint8_t>(s.ctrl3 | EN_OTG))) {
    return false;
  }
  delay(OTG_ENTRY_MS);
  return true;
}

// True once VBUS_STAT reads 7 (OTG), polling up to `capMs`.
inline bool waitOtg(const uint32_t capMs) {
  for (uint32_t waited = 0;; waited += 10) {
    uint8_t status = 0;
    if (readReg(REG_STATUS1, status) && (status & 0x07) == 7) return true;
    if (waited >= capMs) return false;
    delay(10);
  }
}

// True when the gauge reads more than CHARGING_MA of charge current; `ma` is
// the reading. A failed read counts as not charging.
inline bool gaugeCharging(int16_t& ma) {
  ma = 0;
  return readGauge(GAUGE_CURRENT, ma) && ma > CHARGING_MA;
}

// EN_OTG off first, then the saved registers. With nothing saved, only the
// boost goes off and charging is enabled.
inline bool boostOff(const ChargerState& saved) {
  if (!freeink::metalioplus::ensureBooted()) return false;
  uint8_t ctrl3 = 0;
  bool ok = readReg(REG_CTRL3, ctrl3) && writeReg(REG_CTRL3, static_cast<uint8_t>(ctrl3 & ~EN_OTG));
  if (saved.saved) {
    ok = writeReg(REG_VOTG_LO, saved.votgLo) && ok;
    ok = writeReg(REG_VOTG_HI, saved.votgHi) && ok;
    ok = writeReg(REG_IOTG_LO, saved.iotgLo) && ok;
    ok = writeReg(REG_IOTG_HI, saved.iotgHi) && ok;
    ok = writeReg(REG_CTRL1, saved.ctrl1) && ok;
  } else {
    uint8_t ctrl1 = 0;
    ok = readReg(REG_CTRL1, ctrl1) && writeReg(REG_CTRL1, static_cast<uint8_t>(ctrl1 | EN_CHG)) && ok;
  }
  return ok;
}

// Boot: a boost still on means a session did not end; turn it off and charge.
// Returns true when it found one.
inline bool recoverAfterReset() {
  uint8_t ctrl3 = 0;
  if (!freeink::metalioplus::ensureBooted() || !readReg(REG_CTRL3, ctrl3) || (ctrl3 & EN_OTG) == 0) return false;
  boostOff(ChargerState{});
  return true;
}

// Data lines to the USB-OTG controller.
inline void routeToOtg() { freeink::metalioplus::routeUsbToOtg(true); }

// Data lines back to USB Serial/JTAG, with GPIO36 not driven, as after a reset;
// the pull-up keeps it high. With GPIO36 driven high after a session, a DAC in
// the port hissed until a restart; at boot it stays silent (2026-12-08).
inline void releaseRoute() { pinMode(freeink::metalioplus::USB_SWITCH_GPIO, INPUT_PULLUP); }
}  // namespace metalio_plus_usb
}  // namespace echopoint

#endif
