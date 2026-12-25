// Modified by sqidram (2026) for Haven-io: file renamed and sorted by theme (project reorganisation).
// Modified by sqidram (2026) for Haven-io (audit, architecture): output on Serial (console answer).
/*
   Copyright (c) 2024. CRIDP https://github.com/cridp

   Licensed under the Apache License, Version 2.0 (the "License");
   you may not use this file except in compliance with the License.
   You may obtain a copy of the License at

           http://www.apache.org/licenses/LICENSE-2.0

   Unless required by applicable law or agreed to in writing, software
   distributed under the License is distributed on an "AS IS" BASIS,
   WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
   See the License for the specific language governing permissions and
   limitations under the License.
 */
// Modified by sqidram (2026) for Haven-io: renamed (old name "debug_resisters.cpp"),
// only the FSK register dump is kept (the LoRa part and the old PC tool with main() are removed).

#include <Arduino.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <inttypes.h>

#define SX127x_OSCILLATOR_FREQUENCY 32000000.0f

namespace Radio {
void print_op_mode(uint8_t value) {
  Serial.printf("0x01 RegOpMode: %2.2x\n", value);
  if ((value & 0b10000000) == 0b10000000) {
    Serial.printf("\tLongRangeMode=LORA\n");
  } else {
    Serial.printf("\tLongRangeMode=FSK\n");
  }
  if (((value & 0b01000000) >> 6) == 0) {
    Serial.printf("\tAccessSharedReg=Access LoRa registers\n");
  } else {
    Serial.printf("\tAccessSharedReg=Access FSK registers\n");
  }
  if (((value & 0b00001000) >> 3) == 0) {
    Serial.printf("\tLowFrequencyModeOn=High Frequency Mode\n");
  } else {
    Serial.printf("\tLowFrequencyModeOn=Low Frequency Mode\n");
  }
  Serial.printf("sx127x_set_init(SX127x_MODE_STANDBY, SX127x_MODULATION_FSK, device)\n");
  uint8_t mode = (value & 0b111);
  switch (mode) {
    case 0b000:
      Serial.printf("\tMode=SLEEP\n");
      break;
    case 0b001:
      Serial.printf("\tMode=STDBY\n");
      break;
    case 0b010:
      Serial.printf("\tMode=Frequency synthesis TX\n");
      break;
    case 0b011:
      Serial.printf("\tMode=Transmit (TX)\n");
      break;
    case 0b100:
      Serial.printf("\tMode=Frequency synthesis RX (FSRX)\n");
      break;
    case 0b101:
      Serial.printf("\tMode=Receive continuous\n");
      break;
    case 0b110:
      Serial.printf("\tMode=receive single\n");
      break;
    case 0b111:
      Serial.printf("\tMode=Channel activity detection\n");
      break;
  }
  Serial.printf("sx127x_set_mode(sx127x_mode_t opmode, device);\n");
}

void print_ocp(uint8_t value) {
  Serial.printf("0x0b: RegOcp:\n");
  if ((value & 0b100000) != 0) {
    Serial.printf("\tOcpOn=OCP enabled\n");
  } else {
    Serial.printf("\tOcpOn=OCP disabled\n");
  }
  Serial.printf("\tOcpTrim=0x%x\n", (value & 0b11111));
}

double calculate_bw(uint8_t value) {
  uint8_t mantissa = 0;
  switch (((value & 0b11000) >> 3)) {
    case 0b10:
      mantissa = 24;
      break;
    case 0b01:
      mantissa = 20;
      break;
    case 0b00:
      mantissa = 16;
      break;
    case 0b11:
      // invalid - should fail
      mantissa = 0;
      break;
  }
  return 32000000.0 / (mantissa * ((uint32_t) 1 << ((value & 0b111) + 2)));
}

void print_lna(uint8_t value) {
  Serial.printf("0x0c: RegLna:\n");
  Serial.printf("\tLnaGain=%d\n", ((value & 0b11100000) >> 5));
  Serial.printf("\tLnaBoostLf=%d\n", ((value & 0b11000) >> 3));
  if (((value & 0b11)) != 0) {
    Serial.printf("\tLnaBoostHf=Boost on\n");
  } else {
    Serial.printf("\tLnaBoostHf=Default LNA current\n");
  }
}

int dump_fsk_registers(const uint8_t *regs) {
  uint8_t value = regs[0x01];
  print_op_mode(value);
  Serial.printf("0x02: RegBitrateMsb:\n");
  double bit_rate = SX127x_OSCILLATOR_FREQUENCY / (((regs[0x02] << 8) | (regs[0x03])) + regs[0x5D] / 16.0);
  Serial.printf("\tBitRate=%f\n", bit_rate);
  Serial.printf("sx127x_fsk_ook_set_bitrate(%d, device);\n", (uint16_t)bit_rate);
  Serial.printf("0x04: RegFdevMsb\n");
  double freq_deviation = (SX127x_OSCILLATOR_FREQUENCY / (1 << 19)) * (((regs[0x04] & 0b111111) << 8) | regs[0x05]);
  Serial.printf("\tFdev=%f\n", freq_deviation);
  Serial.printf("sx127x_fsk_set_fdev(%d, device);\n", (uint16_t)freq_deviation);
  uint64_t freq = (((uint64_t) regs[0x06]) << 16) | (((uint64_t) regs[0x07]) << 8) | (regs[0x08]);
  Serial.printf("0x06: RegFr:\n");
  freq = (freq * SX127x_OSCILLATOR_FREQUENCY) / (1 << 19);
  Serial.printf("\tFrf=%" PRIu64 "\n", freq);
  Serial.printf("sx127x_set_frequency(%" PRIu64 ", device);\n", freq);
  Serial.printf("0x09: RegPaConfig:\n");
  value = regs[0x09];
  if ((value & 0b10000000) == 0b10000000) {
    Serial.printf("\tPaSelect=PA_BOOST pin\n");
  } else {
    Serial.printf("\tPaSelect=RFO pin\n");
  }
  Serial.printf("\tMaxPower=0x%x\n", ((value & 0b110000) >> 4));
  Serial.printf("\tOutputPower=0x%x\n", ((value & 0b1111)));
  Serial.printf("sx127x_tx_set_pa_config(sx127x_pa_pin_t pin, int power, sx127x *device);");
  Serial.printf("0x0a: RegPaRamp:\n");
  Serial.printf("\tModulationShaping=");
  value = (regs[0x0a] & 0b01100000) >> 5;
  switch (value) {
    case 0b00:
      Serial.printf("No shaping");
      break;
    case 0b01:
      Serial.printf("Gaussian filter BT = 1.0");
      break;
    case 0b10:
      Serial.printf("Gaussian filter BT = 0.5");
      break;
    case 0b11:
      Serial.printf("Gaussian filter BT = 0.3");
      break;
  }
  Serial.printf("\n");
  Serial.printf("\tPaRamp=0x%x\n", (regs[0x0a] & 0b1111));
  print_ocp(regs[0x0b]);
  print_lna(regs[0x0c]);
  Serial.printf("0x0d: RegRxConfig\n");
  if ((regs[0x0d] & 0b10000000) != 0) {
    Serial.printf("\tRestartRxOnCollision=Automatic restart On\n");
  } else {
    Serial.printf("\tRestartRxOnCollision=No automatic Restart\n");
  }
  if ((regs[0x0d] & 0b1000000) != 0) {
    Serial.printf("\tRestartRxWithoutPllLock=Manual Restart of the Receiver\n");
  } else {
    Serial.printf("\tRestartRxWithoutPllLock=No restart\n");
  }
  if ((regs[0x0d] & 0b100000) != 0) {
    Serial.printf("\tRestartRxWithPllLock=Manual Restart of the Receiver\n");
  } else {
    Serial.printf("\tRestartRxWithPllLock=No restart\n");
  }
  if ((regs[0x0d] & 0b10000) != 0) {
    Serial.printf("\tAfcAutoOn=AFC is performed at each receiver startup\n");
  } else {
    Serial.printf("\tAfcAutoOn=No AFC performed at receiver startup\n");
  }
  if ((regs[0x0d] & 0b1000) != 0) {
    Serial.printf("\tAgcAutoOn=LNA gain is controlled by the AGC\n");
  } else {
    Serial.printf("\tAgcAutoOn=LNA gain forced by the LnaGain Setting\n");
  }
  uint8_t trigger_event = (regs[0x0d] & 0b111);
  switch (trigger_event) {
    case 0b000:
      Serial.printf("\tRxTrigger=None\n");
      break;
    case 0b001:
      Serial.printf("\tRxTrigger=RSSI\n");
      break;
    case 0b110:
      Serial.printf("\tRxTrigger=PreambleDetect\n");
      break;
    case 0b111:
      Serial.printf("\tRxTrigger=RSSI and PreambleDetect\n");
      break;
  }
  Serial.printf("sx127x_fsk_ook_rx_set_trigger(SX127X_RX_TRIGGER_PREAMBLE, device)");
  Serial.printf("0x0e: RegRssiConfig\n");
  Serial.printf("\tRssiOffset=%d\n", (regs[0x0e] & 0b11111000) >> 3);
  Serial.printf("\tRssiSmoothing=%d\n", (regs[0x0e] & 0b111));
  Serial.printf("0x0f: RegRssiCollision\n");
  Serial.printf("\tRssiCollisionThreshold=%d\n", (regs[0x0f]));
  Serial.printf("0x10: RegRssiThresh\n");
  Serial.printf("\tRssiThreshold=%d\n", (regs[0x10] / 2));
  Serial.printf("0x11: RegRssiValue\n");
  Serial.printf("\tRssiValue=%f\n", (regs[0x11] / 2.0f));
  Serial.printf("0x12: RegRxBw\n");
  Serial.printf("\tRxBw=%f\n", calculate_bw(regs[0x12]));
  Serial.printf("0x13: RegAfcBw\n");
  Serial.printf("\tAfcBw=%f\n", calculate_bw(regs[0x13]));
  Serial.printf("0x17 0x18 0x19: RegRes TODO\n");
  Serial.printf("0x1a 0x1b 0x1c 0x1d 0x1e: RegAfcFei TODO\n");
  if ((regs[0x1a] & 0b1) == 1) {
    Serial.printf("\tAfcAutoClearOn=AFC register is not cleared at the beginning of the automatic AFC phase\n");
  } else {
    Serial.printf("\tAfcAutoClearOn=AFC register is cleared at the beginning of the automatic AFC phase\n");
  }
  /*    From SKA
				PreambleDetectorOn = ((r.Value >> 7) & 1) == 1;
				PreambleDetectorSize = (byte)(((r.Value >> 5) & 3) + 1);
				PreambleDetectorTol = (byte)(r.Value & 0x1Fu);
*/
  Serial.printf("0x1f: RegPreambleDetect\n");
  if ((regs[0x1f] & 0b10000000) != 0) {
    Serial.printf("\tPreambleDetectorOn=1\n");
  } else {
    Serial.printf("\tPreambleDetectorOn=0\n");
  }
  Serial.printf("\tPreambleDetectorSize=%d\n", ((regs[0x1f] & 0b1100000) >> 5) + 1);
  Serial.printf("\tPreambleDetectorTol=%d\n", (regs[0x1f] & 0b11111));
  Serial.printf("sx127x_fsk_ook_rx_set_preamble_detector(true, 2, 0x0A, device)");
  Serial.printf("0x20: RegRxTimeout1\n");
  Serial.printf("\tTimeoutRxRssi=%d\n", regs[0x20]);
  Serial.printf("0x21: RegRxTimeout2\n");
  Serial.printf("\tTimeoutRxPreamble=%d\n", regs[0x21]);
  Serial.printf("0x22: RegRxTimeout3\n");
  Serial.printf("\tTimeoutSignalSync=%d\n", regs[0x22]);
  Serial.printf("0x23: RegRxDelay\n");
  Serial.printf("\tInterPacketRxDelay=%d\n", regs[0x23]);
  Serial.printf("0x24: RegOsc\n");
  switch (regs[0x24] & 0b111) {
    case 0b000:
      Serial.printf("\tClkOut=FXOSC\n");
      break;
    case 0b001:
      Serial.printf("\tClkOut=FXOSC/2\n");
      break;
    case 0b010:
      Serial.printf("\tClkOut=FXOSC/4\n");
      break;
    case 0b011:
      Serial.printf("\tClkOut=FXOSC/8\n");
      break;
    case 0b100:
      Serial.printf("\tClkOut=FXOSC/16\n");
      break;
    case 0b101:
      Serial.printf("\tClkOut=FXOSC/32\n");
      break;
    case 0b110:
      Serial.printf("\tClkOut=RC (automatically enabled)\n");
      break;
    case 0b111:
      Serial.printf("\tClkOut=OFF\n");
      break;
  }
  Serial.printf("0x25 0x26: RegPreambleMsb\n");
  Serial.printf("\tPreambleSize=%d\n", (regs[0x25] << 8) | regs[0x26]);
  Serial.printf("0x27: RegSyncConfig\n");
  switch ((regs[0x27] & 0b11000000) >> 6) {
    case 0b00:
      Serial.printf("\tAutoRestartRxMode=Off\n");
      break;
    case 0b01:
      Serial.printf("\tAutoRestartRxMode=On, without waiting for the PLL to re-lock\n");
      break;
    case 0b10:
      Serial.printf("\tAutoRestartRxMode=On, wait for the PLL to lock (frequency changed)\n");
      break;
    case 0b11:
      Serial.printf("\tAutoRestartRxMode=Invalid\n");
      break;
  }
  if ((regs[0x27] & 0b100000) != 0) {
    Serial.printf("\tPreamblePolarity=0x55\n");
  } else {
    Serial.printf("\tPreamblePolarity=0xAA\n");
  }
  if ((regs[0x27] & 0b10000) != 0) {
    Serial.printf("\tSyncOn=On\n");
  } else {
    Serial.printf("\tSyncOn=Off\n");
  }
  Serial.printf("sx127x_fsk_ook_set_preamble_type(SX127X_PREAMBLE_55, device)");
  uint8_t sync_size = (regs[0x27] & 0b111) + 1;
  Serial.printf("\tSyncSize=%d\n", sync_size);
  Serial.printf("0x28 -> 0x2F: RegSyncValue\n");
  Serial.printf("\tSyncValue=");
  for (int i = 0; i < sync_size; i++) {
    Serial.printf("%x", regs[0x28 + i]);
  }
  Serial.printf("sx127x_fsk_ook_set_syncword(syncWord, %d, device)\n",sync_size);
  Serial.printf("0x30: RegPacketConfig1\n");
  if ((regs[0x30] & 0b10000000) != 0) {
    Serial.printf("\tPacketFormat=Variable\n");
  } else {
    Serial.printf("\tPacketFormat=Fixed\n");
  }
  switch ((regs[0x30] & 0b1100000) >> 5) {
    case 0b00:
      Serial.printf("\tDcFree=Off (NRZ)\n");
      break;
    case 0b01:
      Serial.printf("\tDcFree=Manchester\n");
      break;
    case 0b10:
      Serial.printf("\tDcFree=Whitening\n");
      break;
    case 0b11:
      Serial.printf("\tDcFree=Invalid\n");
      break;
  }
  Serial.printf("sx127x_fsk_ook_set_packet_format(SX127X_VARIABLE, 255, device)\n");
  if ((regs[0x30] & 0b10000) != 0) {
    Serial.printf("\tCrcOn=1\n");
  } else {
    Serial.printf("\tCrcOn=0\n");
  }
  if ((regs[0x30] & 0b1000) != 0) {
    Serial.printf("\tCrcAutoClearOff=Do not clear FIFO\n");
  } else {
    Serial.printf("\tCrcAutoClearOff=Clear FIFO and restart new packet reception\n");
  }
  switch ((regs[0x30] & 0b110) >> 1) {
    case 0b00:
      Serial.printf("\tAddressFiltering=None\n");
      break;
    case 0b01:
      Serial.printf("\tAddressFiltering=Address field must match NodeAddress\n");
      break;
    case 0b10:
      Serial.printf("\tAddressFiltering=Address field must match NodeAddress or BroadcastAddress\n");
      break;
    case 0b11:
      Serial.printf("\tAddressFiltering=Invalid\n");
      break;
  }
  if ((regs[0x30] & 0b1) != 0) {
    Serial.printf("\tCrcWhiteningType=IBM CRC\n");
  } else {
    Serial.printf("\tCrcWhiteningType=CCITT CRC\n");
  }
  Serial.printf("sx127x_fsk_ook_set_crc(SX127X_CRC_NONE, device)\n");
  Serial.printf("0x31: RegPacketConfig2\n");
  if ((regs[0x31] & 0b1000000) != 0) {
    Serial.printf("\tDataMode=Packet\n");
  } else {
    Serial.printf("\tDataMode=Continuous\n");
  }
  if ((regs[0x31] & 0b100000) != 0) {
    Serial.printf("\tIoHomeOn=1\n");
  } else {
    Serial.printf("\tIoHomeOn=0\n");
  }
  if ((regs[0x31] & 0b1000) != 0) {
    Serial.printf("\tBeaconOn=1\n");
  } else {
    Serial.printf("\tBeaconOn=0\n");
  }
  Serial.printf("\tPayloadLength=%d\n", ((regs[0x31] & 0b111) << 8) | regs[0x32]);
  Serial.printf("0x33: RegNodeAdrs\n");
  Serial.printf("\tNodeAddress=%d\n", regs[0x33]);
  Serial.printf("0x34: RegBroadcastAdrs\n");
  Serial.printf("\tBroadcastAddress=%d\n", regs[0x34]);
  Serial.printf("0x35: RegFifoThresh\n");
  if ((regs[0x35] & 0b10000000) != 0) {
    Serial.printf("\tTxStartCondition=FifoEmpty goes low\n");
  } else {
    Serial.printf("\tTxStartCondition=FifoLevel\n");
  }
  Serial.printf("\tFifoThreshold=%d\n", (regs[0x35] & 0b111111));
  Serial.printf("0x36: RegSeqConfig1\n");
  if ((regs[0x36] & 0b100000) != 0) {
    Serial.printf("\tIdleMode=Sleep mode\n");
  } else {
    Serial.printf("\tIdleMode=Standby mode\n");
  }
  switch ((regs[0x36] & 0b11000) >> 3) {
    case 0b00:
      Serial.printf("\tFromStart=to LowPowerSelection\n");
      break;
    case 0b01:
      Serial.printf("\tFromStart=to Receive state\n");
      break;
    case 0b10:
      Serial.printf("\tFromStart=to Transmit state\n");
      break;
    case 0b11:
      Serial.printf("\tFromStart=to Transmit state on a FifoLevel interrupt\n");
      break;
  }
  if ((regs[0x36] & 0b100) != 0) {
    Serial.printf("\tLowPowerSelection=Idle state with chip on Standby or Sleep mode\n");
  } else {
    Serial.printf("\tLowPowerSelection=SequencerOff state\n");
  }
  if ((regs[0x36] & 0b10) != 0) {
    Serial.printf("\tFromIdle=to Receive state\n");
  } else {
    Serial.printf("\tFromIdle=to Transmit state\n");
  }
  if ((regs[0x36] & 0b1) != 0) {
    Serial.printf("\tFromTransmit=to Receive state on a PacketSent interrupt\n");
  } else {
    Serial.printf("\tFromTransmit=to LowPowerSelection on a PacketSent interrupt\n");
  }
  Serial.printf("0x37: RegSeqConfig2\n");
  switch ((regs[0x37] & 0b11100000) >> 5) {
    case 0b000:
    case 0b111:
      Serial.printf("\tFromReceive=unused\n");
      break;
    case 0b001:
      Serial.printf("\tFromReceive=to PacketReceived state on a PayloadReady interrupt\n");
      break;
    case 0b010:
      Serial.printf("\tFromReceive=to LowPowerSelection on a PayloadReady interrupt\n");
      break;
    case 0b011:
      Serial.printf("\tFromReceive=to PacketReceived state on a CrcOk interrupt\n");
      break;
    case 0b100:
      Serial.printf("\tFromReceive=to SequencerOff state on a Rssi interrupt\n");
      break;
    case 0b101:
      Serial.printf("\tFromReceive=to SequencerOff state on a SyncAddress interrupt\n");
      break;
    case 0b110:
      Serial.printf("\tFromReceive=to SequencerOff state on a PreambleDetect interrupt\n");
      break;
  }
  switch ((regs[0x37] & 0b11000) >> 3) {
    case 0b00:
      Serial.printf("\tFromRxTimeout=to Receive State, via ReceiveRestart\n");
      break;
    case 0b01:
      Serial.printf("\tFromRxTimeout=to Transmit state\n");
      break;
    case 0b10:
      Serial.printf("\tFromRxTimeout=to LowPowerSelection\n");
      break;
    case 0b11:
      Serial.printf("\tFromRxTimeout=to SequencerOff state\n");
      break;
  }
  switch ((regs[0x37] & 0b111)) {
    case 0b000:
      Serial.printf("\tFromPacketReceived=to SequencerOff state\n");
      break;
    case 0b001:
      Serial.printf("\tFromPacketReceived=to Transmit state on a FifoEmpty interrupt\n");
      break;
    case 0b010:
      Serial.printf("\tFromPacketReceived=to LowPowerSelection\n");
      break;
    case 0b011:
      Serial.printf("\tFromPacketReceived=to Receive via FS mode, if frequency was changed\n");
      break;
    case 0b100:
      Serial.printf("\tFromPacketReceived=to Receive state\n");
      break;
  }
  Serial.printf("0x38: RegTimerResol\n");
  switch ((regs[0x38] & 0b1100) >> 2) {
    case 0b00:
      Serial.printf("\tTimer1Resolution=disabled\n");
      break;
    case 0b01:
      Serial.printf("\tTimer1Resolution=64 us\n");
      break;
    case 0b10:
      Serial.printf("\tTimer1Resolution=4.1 ms\n");
      break;
    case 0b11:
      Serial.printf("\tTimer1Resolution=262 ms\n");
      break;
  }
  switch ((regs[0x38] & 0b11)) {
    case 0b00:
      Serial.printf("\tTimer2Resolution=disabled\n");
      break;
    case 0b01:
      Serial.printf("\tTimer2Resolution=64 us\n");
      break;
    case 0b10:
      Serial.printf("\tTimer2Resolution=4.1 ms\n");
      break;
    case 0b11:
      Serial.printf("\tTimer2Resolution=262 ms\n");
      break;
  }
  Serial.printf("0x39: RegTimer1Coef\n");
  Serial.printf("\tTimer1Coefficient=%d\n", regs[0x39]);
  Serial.printf("0x3a: RegTimer2Coef\n");
  Serial.printf("\tTimer2Coefficient=%d\n", regs[0x3a]);
  Serial.printf("0x3b: RegImageCal\n");
  if ((regs[0x3b] & 0b10000000) != 0) {
    Serial.printf("\tAutoImageCalOn=1\n");
  } else {
    Serial.printf("\tAutoImageCalOn=0\n");
  }
  if ((regs[0x3b] & 0b1000) != 0) {
    Serial.printf("\tTempChange=Temperature change greater than TempThreshold\n");
  } else {
    Serial.printf("\tTempChange=Temperature change lower than TempThreshold\n");
  }
  switch ((regs[0x3b] & 0b110) >> 1) {
    case 0b00:
      Serial.printf("\tTempThreshold=5 °C\n");
      break;
    case 0b01:
      Serial.printf("\tTempThreshold=10 °C\n");
      break;
    case 0b10:
      Serial.printf("\tTempThreshold=15 °C\n");
      break;
    case 0b11:
      Serial.printf("\tTempThreshold=20 °C\n");
      break;
  }
  if ((regs[0x3b] & 0b1) != 0) {
    Serial.printf("\tTempChange=Temperature monitoring stopped\n");
  } else {
    Serial.printf("\tTempChange=Temperature monitoring done in all modes except Sleep and Standby\n");
  }
  Serial.printf("0x3c: RegTemp\n");
  Serial.printf("\tTempValue=%d\n", regs[0x3c]);
  Serial.printf("0x3d: RegLowBat\n");
  if ((regs[0x3d] & 0b1000) != 0) {
    Serial.printf("\tLowBatOn=1\n");
  } else {
    Serial.printf("\tLowBatOn=0\n");
  }
  switch ((regs[0x3d] & 0b111)) {
    case 0b000:
      Serial.printf("\tLowBatTrim=1.695 V\n");
      break;
    case 0b001:
      Serial.printf("\tLowBatTrim=1.764 V\n");
      break;
    case 0b010:
      Serial.printf("\tLowBatTrim=1.835 V\n");
      break;
    case 0b011:
      Serial.printf("\tLowBatTrim=1.905 V\n");
      break;
    case 0b100:
      Serial.printf("\tLowBatTrim=1.976 V\n");
      break;
    case 0b101:
      Serial.printf("\tLowBatTrim=2.045 V\n");
      break;
    case 0b110:
      Serial.printf("\tLowBatTrim=2.116 V\n");
      break;
    case 0b111:
      Serial.printf("\tLowBatTrim=2.185 V\n");
      break;
  }
  Serial.printf("0x40: RegDioMapping1, check 0x31 RegPacketCnfig2\n");
  if ((regs[0x31] & 0b1000000) != 0) {
    uint8_t dio0 = ((regs[0x40] & 0b11000000) >> 6);
    uint8_t dio1 = ((regs[0x40] & 0b00110000) >> 4);
    uint8_t dio2 = ((regs[0x40] & 0b00001100) >> 2);
    uint8_t dio3 = ((regs[0x40] & 0b00000011));
    uint8_t dio4 = ((regs[0x41] & 0b11000000) >> 6);
    uint8_t dio5 = ((regs[0x41] & 0b00110000) >> 4);
    uint8_t mode = (regs[0x01] & 0b111);
    switch (mode) {
      case 0b000:
        switch (dio1) {
          case 0b00:
            Serial.printf("\tDIO1=FifoLevel\n");
            break;
          case 0b01:
            Serial.printf("\tDIO1=FifoEmpty\n");
            break;
          case 0b10:
            Serial.printf("\tDIO1=FifoFull\n");
            break;
        }
        switch (dio2) {
          case 0b00:
          case 0b10:
          case 0b11:
            Serial.printf("\tDIO2=FifoFull\n");
            break;
        }
        switch (dio3) {
          case 0b00:
          case 0b10:
          case 0b11:
            Serial.printf("\tDIO3=FifoEmpty\n");
            break;
        }
        if (dio5 == 0b00) {
          Serial.printf("\tDIO5=ClkOut if RC\n");
        }
        break;
      case 0b001:
      case 0b010:
      case 0b100:
        if (dio0 == 0b11) {
          Serial.printf("\tDIO0=TempChange / LowBat\n");
        }
        switch (dio1) {
          case 0b00:
            Serial.printf("\tDIO1=FifoLevel\n");
            break;
          case 0b01:
            Serial.printf("\tDIO1=FifoEmpty\n");
            break;
          case 0b10:
            Serial.printf("\tDIO1=FifoFull\n");
            break;
        }
        switch (dio2) {
          case 0b00:
          case 0b10:
          case 0b11:
            Serial.printf("\tDIO2=FifoFull\n");
            break;
        }
        switch (dio3) {
          case 0b00:
          case 0b10:
          case 0b11:
            Serial.printf("\tDIO3=FifoEmpty\n");
            break;
        }
        if (dio4 == 0b00) {
          Serial.printf("\tDIO4=TempChange / LowBat\n");
        }
        switch (dio5) {
          case 0b00:
            Serial.printf("\tDIO5=ClkOut\n");
            break;
          case 0b11:
            Serial.printf("\tDIO5=ModeReady\n");
            break;
        }
        break;
      case 0b011:
        switch (dio0) {
          case 0b00:
            Serial.printf("\tDIO0=PacketSent\n");
            break;
          case 0b11:
            Serial.printf("\tDIO0=TempChange / LowBat\n");
            break;
        }
        switch (dio1) {
          case 0b00:
            Serial.printf("\tDIO1=FifoLevel\n");
            break;
          case 0b01:
            Serial.printf("\tDIO1=FifoEmpty\n");
            break;
          case 0b10:
            Serial.printf("\tDIO1=FifoFull\n");
            break;
        }
        switch (dio2) {
          case 0b00:
          case 0b10:
          case 0b11:
            Serial.printf("\tDIO2=FifoFull\n");
            break;
        }
        switch (dio3) {
          case 0b00:
          case 0b10:
          case 0b11:
            Serial.printf("\tDIO3=FifoEmpty\n");
            break;
          case 0b01:
            Serial.printf("\tDIO3=TxReady\n");
            break;
        }
        if (dio4 == 0b00) {
          Serial.printf("\tDIO4=TempChange / LowBat\n");
        }
        switch (dio5) {
          case 0b00:
            Serial.printf("\tDIO5=ClkOut\n");
            break;
          case 0b01:
            Serial.printf("\tDIO5=PllLock\n");
            break;
          case 0b10:
            Serial.printf("\tDIO5=Data\n");
            break;
          case 0b11:
            Serial.printf("\tDIO5=ModeReady\n");
            break;
        }
        break;
      case 0b101:
      case 0b110:
        switch (dio0) {
          case 0b00:
            Serial.printf("\tDIO0=PayloadReady\n");
            break;
          case 0b01:
            Serial.printf("\tDIO0=CrcOk\n");
            break;
          case 0b11:
            Serial.printf("\tDIO0=TempChange / LowBat\n");
            break;
        }
        switch (dio1) {
          case 0b00:
            Serial.printf("\tDIO1=FifoLevel\n");
            break;
          case 0b01:
            Serial.printf("\tDIO1=FifoEmpty\n");
            break;
          case 0b10:
            Serial.printf("\tDIO1=FifoFull\n");
            break;
        }
        switch (dio2) {
          case 0b00:
            Serial.printf("\tDIO2=FifoFull\n");
            break;
          case 0b01:
            Serial.printf("\tDIO2=RxReady\n");
            break;
          case 0b10:
            Serial.printf("\tDIO2=Timeout\n");
            break;
          case 0b11:
            Serial.printf("\tDIO2=SyncAddress\n");
            break;
        }
        switch (dio3) {
          case 0b00:
          case 0b10:
          case 0b11:
            Serial.printf("\tDIO3=FifoEmpty\n");
            break;
        }
        switch (dio4) {
          case 0b00:
            Serial.printf("\tDIO4=TempChange / LowBat\n");
            break;
          case 0b01:
            Serial.printf("\tDIO4=PllLock\n");
            break;
          case 0b10:
            Serial.printf("\tDIO4=Timeout\n");
            break;
          case 0b11:
            Serial.printf("\tDIO4=Rssi/Preamble Detect\n");
            break;
        }
        switch (dio5) {
          case 0b00:
            Serial.printf("\tDIO5=ClkOut\n");
            break;
          case 0b01:
            Serial.printf("\tDIO5=PllLock\n");
            break;
          case 0b10:
            Serial.printf("\tDIO5=Data\n");
            break;
          case 0b11:
            Serial.printf("\tDIO5=ModeReady\n");
            break;
        }
        break;
    }
  } else {
    Serial.printf("\tDIO mapping in Continuous mode\n");
  }
  Serial.printf("0x41: RegDioMapping2\n");
  if ((regs[0x41] & 0b1) != 0) {
    Serial.printf("\tMapPreambleDetect=PreambleDetect interrupt\n");
  } else {
    Serial.printf("\tMapPreambleDetect=Rssi interrupt\n");
  }
  Serial.printf("0x44: RegPllHop\n");
  Serial.printf("\tFastHopOn=%d\n", ((regs[0x44] & 0b10000000) >> 7));
  Serial.printf("0x4b: RegTcxo\n");
  Serial.printf("\tTcxoInputOn=%d\n", ((regs[0x4b] & 0b10000) >> 4));
  Serial.printf("0x4d: RegPaDac\n");
  if ((regs[0x4d] & 0b111) == 0x04) {
    Serial.printf("\tPaDac=Default\n");
  } else if ((regs[0x4d] & 0b111) == 0x07) {
    Serial.printf("\tPaDac=+20dBm on PA_BOOST\n");
  } else {
    Serial.printf("\tPaDac=Invalid\n");
  }
  return EXIT_SUCCESS;
}

} // namespace Radio
