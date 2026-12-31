// Modified by sqidram (2026) for Haven-io: file renamed and sorted by theme (project reorganisation).
// Modified by sqidram (2026) for Haven-io (cleanup): old commented-out code removed.
// Modified by sqidram (2026) for Haven-io: 1W packet length check.
// Modified by sqidram (2026) for Haven-io: frame direction computed without source_originator (always empty); unused variable removed.
// Modified by sqidram (2026) for Haven-io (audit, quality): IRAM_ATTR removed (task code).
// Modified by sqidram (2026) for Haven-io (audit, architecture): decode() returns one line of text (decodeToString removed: it was a second copy).
// Modified by sqidram (2026) for Haven-io: hexadecimal fields through bytesToHexString (no C++ streams).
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

#include "protocol/iohc_packet.h"
#include <cstdio>
#include <cstring>
#include <esp_attr.h>
#include "core/utils.h"
#include "protocol/iohc_crypto.h"  // bytesToHexString
#include <cstdarg>

namespace IOHC {
    // haven-io (audit, architecture): adds printf-style text to out.
    static void appendf(std::string &out, const char *format, ...) __attribute__((format(printf, 2, 3)));
    static void appendf(std::string &out, const char *format, ...) {
        char buf[160];
        va_list args;
        va_start(args, format);
        vsnprintf(buf, sizeof(buf), format, args);
        va_end(args);
        out += buf;
    }

    // haven-io (audit, architecture): returns the decoded frame as one line of text; the
    // caller logs it. Before, it printed on the serial port while a second, shorter copy
    // (decodeToString) built the text for the web page.
    std::string iohcPacket::decode(bool verbosity) {
        std::string out;
        const auto currentPacketStamp = packetStamp.load();
        auto currentRelStamp = relStamp.load();

        if (currentPacketStamp - currentRelStamp > 500000L) {
            relStamp.store(currentPacketStamp); // - this->relStamp;
            currentRelStamp = currentPacketStamp;
        }
        char _dir[3] = {};
        if (this->payload.packet.header.CtrlByte1.asStruct.Protocol) _dir[0] = '>';
        else if (this->payload.packet.header.CtrlByte1.asStruct.StartFrame && !this->payload.packet.header.CtrlByte1.asStruct.EndFrame) _dir[0] = '>';
        else if (!this->payload.packet.header.CtrlByte1.asStruct.StartFrame && this->payload.packet.header.CtrlByte1.asStruct.EndFrame) _dir[0] = '<';
        else _dir[0] = ' ';

        appendf(out, "(%2.2u) %1xW S %s E %s ", this->payload.packet.header.CtrlByte1.asStruct.MsgLen,
               this->payload.packet.header.CtrlByte1.asStruct.Protocol ? 1 : 2,
               this->payload.packet.header.CtrlByte1.asStruct.StartFrame ? "1" : "0",
               this->payload.packet.header.CtrlByte1.asStruct.EndFrame ? "1" : "0");

        if (this->payload.packet.header.CtrlByte2.asStruct.LPM) appendf(out, "[LPM]");
        if (this->payload.packet.header.CtrlByte2.asStruct.Beacon) appendf(out, "[B]");
        if (this->payload.packet.header.CtrlByte2.asStruct.Routed) appendf(out, "[R]");
        if (this->payload.packet.header.CtrlByte2.asStruct.Prio) appendf(out, "[PRIO]");
        if (this->payload.packet.header.CtrlByte2.asStruct.Unk2) appendf(out, "[U2]");
        if (this->payload.packet.header.CtrlByte2.asStruct.Unk3) appendf(out, "[U3]");
        if (this->payload.packet.header.CtrlByte2.asStruct.Version)
            appendf(out, "[V]%u", this->payload.packet.header.CtrlByte2.asStruct.Version);


        appendf(out, "\tFROM %2.2X%2.2X%2.2X TO %2.2X%2.2X%2.2X CMD %2.2X",
               this->payload.packet.header.source[0], this->payload.packet.header.source[1],
               this->payload.packet.header.source[2],
               this->payload.packet.header.target[0], this->payload.packet.header.target[1],
               this->payload.packet.header.target[2],
               this->payload.packet.header.cmd);

        if (verbosity) appendf(out, " +%03.3f\t", static_cast<float>(currentPacketStamp - currentRelStamp)/1000.0);
        appendf(out, " %s ", _dir);

        uint8_t dataLen = this->buffer_length >= sizeof(_header)
                              ? this->buffer_length - sizeof(_header)
                              : 0;
        appendf(out, " DATA(%2.2u) ", dataLen);

        // 1W fields
        if (this->payload.packet.header.CtrlByte1.asStruct.Protocol) {
            // haven-io: a too-short 1W packet (noise) is not decoded (from djbenbe, commit 5067cc6)
            if (dataLen < 8) {
                appendf(out, " INVALID 1W DATA LENGTH %u (expected >=8)", dataLen);
                return out;
            }
            std::string msg_data = bytesToHexString(this->payload.buffer + 9, dataLen);
            appendf(out, " %s", msg_data.c_str());

            switch (this->payload.packet.header.cmd) {
                case 0x30: {
                    appendf(out, "\tMANU %X DATA %X ", this->payload.packet.msg.p0x30.man_id, this->payload.packet.msg.p0x30.data);
                    appendf(out, "\tKEY %s SEQ %s ", bytesToHexString(this->payload.packet.msg.p0x30.enc_key, 16).c_str(),
                           bytesToHexString(this->payload.packet.msg.p0x30.sequence, 2).c_str());
                    break;
                }
                case 0x2E:
                case 0x39: {
                    appendf(out, "\tDATA %X ", this->payload.packet.msg.p0x2e.data);
                    appendf(out, "\tSEQ %s MAC %s ", bytesToHexString(this->payload.packet.msg.p0x2e.sequence, 2).c_str(),
                           bytesToHexString(this->payload.packet.msg.p0x2e.hmac, 6).c_str());
                    break;
                }
                case 0x20: {
                    if (dataLen == 13) {
                        appendf(out, "\tSEQ %s MAC %s ",
                               bytesToHexString(this->payload.packet.msg.p0x20_13.sequence, 2).c_str(),
                               bytesToHexString(this->payload.packet.msg.p0x20_13.hmac, 6).c_str());
                        auto main = static_cast<unsigned>((this->payload.packet.msg.p0x20_13.main[0] << 8) | this->payload.packet.msg.p0x20_13.main[1]);
                        appendf(out, " Manuf %X Acei %X Main %X fp1 %X ", this->payload.packet.msg.p0x20_13.origin,
                               this->payload.packet.msg.p0x20_13.acei.asByte, main,
                               this->payload.packet.msg.p0x20_13.fp1
                               );

                    }
                    if (dataLen == 15) {
                        appendf(out, "\tSEQ %s MAC %s ",
                               bytesToHexString(this->payload.packet.msg.p0x20_15.sequence, 2).c_str(),
                               bytesToHexString(this->payload.packet.msg.p0x20_15.hmac, 6).c_str());
                        auto main = static_cast<unsigned>(  (this->payload.packet.msg.p0x20_15.main[0] << 8) | this->payload.packet.msg.p0x20_15.main[1]);
                        appendf(out, " Manuf %X Acei %X Main %X fp1 %X fp2 %X fp3 %X ", this->payload.packet.msg.p0x20_15.origin,
                               this->payload.packet.msg.p0x20_15.acei.asByte, main,
                               this->payload.packet.msg.p0x20_15.fp1,
                               this->payload.packet.msg.p0x20_15.fp2,
                               this->payload.packet.msg.p0x20_15.fp3);

                    }
                                        if (dataLen == 16) {
                        appendf(out, "\tSEQ %s MAC %s ",
                               bytesToHexString(this->payload.packet.msg.p0x20_16.sequence, 2).c_str(),
                               bytesToHexString(this->payload.packet.msg.p0x20_16.hmac, 6).c_str());
                        auto main = static_cast<unsigned>((this->payload.packet.msg.p0x20_16.main[0] << 8) | this->payload.packet.msg.p0x20_16.main[1]);
                        auto data = static_cast<unsigned>((this->payload.packet.msg.p0x20_16.data[0] << 8) | this->payload.packet.msg.p0x20_16.data[1]);
                        appendf(out, " Manu %X Acei %X Main %4X fp1 %X fp2 %X Data %4X", this->payload.packet.msg.p0x20_16.origin,
                               this->payload.packet.msg.p0x20_16.acei.asByte, main,
                               this->payload.packet.msg.p0x20_16.fp1,
                               this->payload.packet.msg.p0x20_16.fp2, data);

                    }

                    break;
                }
                case 0x28:
                case 0x01:
                case 0x00: {

                    if (dataLen == 13) {
                        appendf(out, "\tSEQ %s MAC %s ",
                               bytesToHexString(this->payload.packet.msg.p0x01_13.sequence, 2).c_str(),
                               bytesToHexString(this->payload.packet.msg.p0x01_13.hmac, 6).c_str());
                        auto main = static_cast<unsigned>((this->payload.packet.msg.p0x01_13.main));
                        appendf(out, " Org %X Acei %X Main %X fp1 %X fp2 %X ", this->payload.packet.msg.p0x01_13.origin,
                               this->payload.packet.msg.p0x01_13.acei.asByte, main,
                               this->payload.packet.msg.p0x01_13.fp1,
                               this->payload.packet.msg.p0x01_13.fp2);

                        auto acei = this->payload.packet.msg.p0x01_13.acei;
                        appendf(out, " Acei %u %u %u %u ", acei.asStruct.level, acei.asStruct.service, acei.asStruct.extended, acei.asStruct.isvalid);
                    }
                    if (dataLen == 14) {
                        appendf(out, "\tSEQ %s MAC %s ",
                               bytesToHexString(this->payload.packet.msg.p0x00_14.sequence, 2).c_str(),
                               bytesToHexString(this->payload.packet.msg.p0x00_14.hmac, 6).c_str());
                        auto main = static_cast<unsigned>((this->payload.packet.msg.p0x00_14.main[0] << 8));
                        appendf(out, " Org %X Acei %X Main %X fp1 %X fp2 %X ", this->payload.packet.msg.p0x00_14.origin,
                               this->payload.packet.msg.p0x00_14.acei.asByte, main,
                               this->payload.packet.msg.p0x00_14.fp1,
                               this->payload.packet.msg.p0x00_14.fp2);

                        auto acei = this->payload.packet.msg.p0x00_14.acei;
                        appendf(out, " Acei %u %u %u %u ", acei.asStruct.level, acei.asStruct.service, acei.asStruct.extended, acei.asStruct.isvalid);
                    }
                    if (dataLen == 16) {
                        appendf(out, "\tSEQ %s MAC %s ",
                               bytesToHexString(this->payload.packet.msg.p0x00_16.sequence, 2).c_str(),
                               bytesToHexString(this->payload.packet.msg.p0x00_16.hmac, 6).c_str());
                        auto main = static_cast<unsigned>((this->payload.packet.msg.p0x00_16.main[0] << 8) | this->payload.packet.msg.p0x00_16.main[1]);
                        auto data = static_cast<unsigned>((this->payload.packet.msg.p0x00_16.data[0] << 8) | this->payload.packet.msg.p0x00_16.data[1]);
                        appendf(out, " Org %X Acei %X Main %4X fp1 %X fp2 %X Data %4X", this->payload.packet.msg.p0x00_16.origin,
                               this->payload.packet.msg.p0x00_16.acei.asByte, main,
                               this->payload.packet.msg.p0x00_16.fp1,
                               this->payload.packet.msg.p0x00_16.fp2, data);

                        auto acei = this->payload.packet.msg.p0x00_16.acei;
                        appendf(out, " Acei %u %u %u %u ", acei.asStruct.level, acei.asStruct.service, acei.asStruct.extended, acei.asStruct.isvalid);
                    }
                    break;
                }
                default:
                    break;
            }
            uint16_t broadcast = ((this->payload.packet.header.target[1]) << 2) | ( (this->payload.packet.header.target[2] >> 6) & 0x03);
            const char* typeName = sDevicesType[broadcast].c_str();
            appendf(out, " Type %s ", typeName);
        }
        // 2W fields
        else {
            if (dataLen != 0) {
                std::string msg_data = bytesToHexString(this->payload.buffer + 9, dataLen);
                appendf(out, " %s", msg_data.c_str());
                if (this->payload.packet.header.cmd == 0x00 || this->payload.packet.header.cmd == 0x01) {
                    auto main = static_cast<unsigned>((this->payload.packet.msg.p0x01_13.main));
                    appendf(out, " Org %X Acei %X Main %X fp1 %X fp2 %X ", this->payload.packet.msg.p0x01_13.origin,
                           this->payload.packet.msg.p0x01_13.acei.asByte, main, this->payload.packet.msg.p0x01_13.fp1,
                           this->payload.packet.msg.p0x01_13.fp2);

                    auto acei = this->payload.packet.msg.p0x01_13.acei;
                    appendf(out, " Acei %u %u %u %u ", acei.asStruct.level, acei.asStruct.service, acei.asStruct.extended, acei.asStruct.isvalid);
                }
            }
        }

        relStamp.store(currentPacketStamp);
        return out;
    }

}
