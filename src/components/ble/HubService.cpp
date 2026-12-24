/*  Copyright (C) 2026 InfiniTime contributors

    This file is part of InfiniTime.

    InfiniTime is free software: you can redistribute it and/or modify
    it under the terms of the GNU General Public License as published
    by the Free Software Foundation, either version 3 of the License, or
    (at your option) any later version.

    InfiniTime is distributed in the hope that it will be useful,
    but WITHOUT ANY WARRANTY; without even the implied warranty of
    MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
    GNU General Public License for more details.

    You should have received a copy of the GNU General Public License
    along with this program.  If not, see <https://www.gnu.org/licenses/>.
*/

#include "components/ble/HubService.h"
#include "components/datetime/DateTimeController.h"

#include <chrono>
#include <cstring>
#include <FreeRTOS.h>
#include <task.h>

using namespace Pinetime::Controllers;

namespace {
  uint32_t ReadUInt32(const uint8_t* data) {
    return data[0] + (data[1] << 8) + (static_cast<uint32_t>(data[2]) << 16) + (static_cast<uint32_t>(data[3]) << 24);
  }

  bool IsValidIconSize(uint8_t size) {
    return size >= 1 && size <= HubService::maximumIconSize;
  }

  // Printable ASCII and two-byte UTF-8 sequences only. The character limit
  // also bounds the size to maximumTextSize.
  bool IsValidText(const uint8_t* text, uint8_t size) {
    uint8_t characterCount = 0;
    uint8_t index = 0;
    while (index < size) {
      if (text[index] >= 0x20 && text[index] <= 0x7E) {
        index += 1;
      } else if (text[index] >= 0xC2 && text[index] <= 0xDF && index + 1 < size && (text[index + 1] & 0xC0) == 0x80) {
        index += 2;
      } else {
        return false;
      }
      characterCount++;
    }
    return characterCount >= 1 && characterCount <= HubService::maximumTextCharacters;
  }
}

int HubCallback(uint16_t /*connHandle*/, uint16_t /*attrHandle*/, struct ble_gatt_access_ctxt* ctxt, void* arg) {
  return static_cast<Pinetime::Controllers::HubService*>(arg)->OnWrite(ctxt);
}

HubService::HubService(DateTime& dateTimeController) : dateTimeController {dateTimeController} {
}

void HubService::Init() {
  ble_gatts_count_cfg(serviceDefinition);
  ble_gatts_add_svcs(serviceDefinition);
}

// Anything but a fully valid frame is ignored with a success status, like
// the other phone-written services, and leaves the table untouched.
int HubService::OnWrite(struct ble_gatt_access_ctxt* ctxt) {
  if (ctxt->op != BLE_GATT_ACCESS_OP_WRITE_CHR) {
    return 0;
  }
  // The packet length, not om_len: a long (prepared) write arrives as an mbuf chain.
  const uint16_t length = OS_MBUF_PKTLEN(ctxt->om);
  if (length < clearFrameSize || length > maximumFrameSize) {
    return 0;
  }
  uint8_t frame[maximumFrameSize];
  if (os_mbuf_copydata(ctxt->om, 0, length, frame) != 0) {
    return 0;
  }
  if (frame[0] != frameVersion) {
    return 0;
  }
  // The source byte means nothing to clear-all, so only the opcodes that use
  // it reject the reserved value 0.
  const uint8_t sourceId = frame[2];
  const bool isClearAll = static_cast<Opcode>(frame[1]) == Opcode::ClearAll;
  const bool isSetText = static_cast<Opcode>(frame[1]) == Opcode::SetText;
  if (sourceId == 0 && !isClearAll) {
    return 0;
  }

  switch (static_cast<Opcode>(frame[1])) {
    case Opcode::SetTime:
    case Opcode::SetText: {
      if (length < setHeaderSize) {
        return 0;
      }
      const uint8_t width = frame[8];
      const uint8_t height = frame[9];
      const uint8_t textSize = isSetText ? frame[3] : 0;
      if (!IsValidIconSize(width) || !IsValidIconSize(height) || length != setHeaderSize + BitmapSize(width, height) + textSize) {
        return 0;
      }
      if (isSetText && !IsValidText(&frame[length - textSize], textSize)) {
        return 0;
      }
      Set(frame, width, height, textSize);
      break;
    }
    case Opcode::ClearSource:
      if (length == clearFrameSize) {
        ClearSource(sourceId);
      }
      break;
    case Opcode::ClearAll:
      if (length == clearFrameSize) {
        ClearAll();
      }
      break;
    default:
      break;
  }
  return 0;
}

// Called with a fully validated frame. The critical section keeps the
// display task from copying a half-written slot.
void HubService::Set(const uint8_t* frame, uint8_t width, uint8_t height, uint8_t textSize) {
  const uint8_t sourceId = frame[2];
  const uint32_t nowUtcSeconds = NowUtcSeconds();
  taskENTER_CRITICAL();
  EventSlot& slot = slots[SlotIndexForSet(sourceId, nowUtcSeconds)];
  slot.utcSeconds = ReadUInt32(&frame[4]);
  slot.sourceId = sourceId;
  slot.width = width;
  slot.height = height;
  slot.valid = true;
  std::memcpy(slot.bitmap.data(), &frame[setHeaderSize], BitmapSize(width, height));
  std::memcpy(slot.text.data(), &frame[setHeaderSize + BitmapSize(width, height)], textSize);
  slot.text[textSize] = '\0';
  writeGeneration++;
  taskEXIT_CRITICAL();
}

void HubService::ClearSource(uint8_t sourceId) {
  taskENTER_CRITICAL();
  for (auto& slot : slots) {
    if (slot.valid && slot.sourceId == sourceId) {
      slot.valid = false;
    }
  }
  taskEXIT_CRITICAL();
}

void HubService::ClearAll() {
  taskENTER_CRITICAL();
  for (auto& slot : slots) {
    slot.valid = false;
  }
  taskEXIT_CRITICAL();
}

// One slot per source. With all four taken by other sources, an expired
// one is the cheapest loss; failing that, IsCheaperLoss decides.
uint8_t HubService::SlotIndexForSet(uint8_t sourceId, uint32_t nowUtcSeconds) const {
  for (uint8_t index = 0; index < slotCount; index++) {
    if (slots[index].valid && slots[index].sourceId == sourceId) {
      return index;
    }
  }
  for (uint8_t index = 0; index < slotCount; index++) {
    if (!slots[index].valid) {
      return index;
    }
  }
  for (uint8_t index = 0; index < slotCount; index++) {
    if (slots[index].utcSeconds <= nowUtcSeconds) {
      return index;
    }
  }
  uint8_t cheapestIndex = 0;
  for (uint8_t index = 1; index < slotCount; index++) {
    if (IsCheaperLoss(slots[index], slots[cheapestIndex])) {
      cheapestIndex = index;
    }
  }
  return cheapestIndex;
}

// The reverse of the corner's order: it shows a timed event before any text,
// the soonest of the events and the highest source id of the texts.
bool HubService::IsCheaperLoss(const EventSlot& slot, const EventSlot& other) {
  if (slot.IsText() != other.IsText()) {
    return slot.IsText();
  }
  return slot.IsText() ? slot.sourceId < other.sourceId : slot.utcSeconds > other.utcSeconds;
}

std::optional<HubService::Event> HubService::Soonest(uint32_t nowUtcSeconds) const {
  std::optional<Event> soonest;
  taskENTER_CRITICAL();
  const EventSlot* soonestSlot = nullptr;
  for (const auto& slot : slots) {
    if (slot.valid && !slot.IsText() && slot.utcSeconds > nowUtcSeconds &&
        (soonestSlot == nullptr || slot.utcSeconds < soonestSlot->utcSeconds)) {
      soonestSlot = &slot;
    }
  }
  if (soonestSlot != nullptr) {
    soonest = CopyOf(*soonestSlot);
  }
  taskEXIT_CRITICAL();
  return soonest;
}

std::optional<HubService::Event> HubService::TopText(uint32_t nowUtcSeconds) const {
  std::optional<Event> topText;
  taskENTER_CRITICAL();
  const EventSlot* topSlot = nullptr;
  for (const auto& slot : slots) {
    if (slot.valid && slot.IsText() && slot.utcSeconds > nowUtcSeconds && (topSlot == nullptr || slot.sourceId > topSlot->sourceId)) {
      topSlot = &slot;
    }
  }
  if (topSlot != nullptr) {
    topText = CopyOf(*topSlot);
  }
  taskEXIT_CRITICAL();
  return topText;
}

// Called inside a critical section.
HubService::Event HubService::CopyOf(const EventSlot& slot) const {
  return {slot.utcSeconds, slot.sourceId, slot.width, slot.height, writeGeneration, slot.bitmap, slot.text};
}

uint32_t HubService::NowUtcSeconds() const {
  return static_cast<uint32_t>(
    std::chrono::duration_cast<std::chrono::seconds>(dateTimeController.UTCDateTime().time_since_epoch()).count());
}
