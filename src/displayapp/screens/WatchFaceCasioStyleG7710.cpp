#include "displayapp/screens/WatchFaceCasioStyleG7710.h"

#include <lvgl/lvgl.h>
#include <cstdio>
#include <cstring>
#include "displayapp/screens/BatteryIcon.h"
#include "displayapp/screens/BleIcon.h"
#include "displayapp/screens/NotificationIcon.h"
#include "displayapp/screens/Symbols.h"
#include "displayapp/InfiniTimeTheme.h"
#include "components/alarm/AlarmController.h"
#include "components/battery/BatteryController.h"
#include "components/ble/BleController.h"
#include "components/ble/NotificationManager.h"
#include "components/heartrate/HeartRateController.h"
#include "components/motion/MotionController.h"
#include "components/settings/Settings.h"
using namespace Pinetime::Applications::Screens;

namespace {
  // HH:MM is ambiguous beyond a day; for the alarm the window also matters
  // for Weekdays recurrence over a weekend.
  constexpr uint32_t cornerWindowSeconds = 60 * 60 * 24;
}

WatchFaceCasioStyleG7710::WatchFaceCasioStyleG7710(Controllers::DateTime& dateTimeController,
                                                   const Controllers::Battery& batteryController,
                                                   const Controllers::Ble& bleController,
                                                   const Controllers::AlarmController& alarmController,
                                                   Controllers::HubService* hubService,
                                                   Controllers::NotificationManager& notificatioManager,
                                                   Controllers::Settings& settingsController,
                                                   Controllers::HeartRateController& heartRateController,
                                                   Controllers::MotionController& motionController,
                                                   Controllers::FS& filesystem)
  : currentDateTime {{}},
    batteryIcon(false),
    dateTimeController {dateTimeController},
    batteryController {batteryController},
    bleController {bleController},
    alarmController {alarmController},
    hubService {hubService},
    notificatioManager {notificatioManager},
    settingsController {settingsController},
    heartRateController {heartRateController},
    motionController {motionController} {

  lfs_file f = {};
  if (filesystem.FileOpen(&f, "/fonts/lv_font_dots_40.bin", LFS_O_RDONLY) >= 0) {
    filesystem.FileClose(&f);
    font_dot40 = lv_font_load("F:/fonts/lv_font_dots_40.bin");
  }

  if (filesystem.FileOpen(&f, "/fonts/7segments_40.bin", LFS_O_RDONLY) >= 0) {
    filesystem.FileClose(&f);
    font_segment40 = lv_font_load("F:/fonts/7segments_40.bin");
  }

  if (filesystem.FileOpen(&f, "/fonts/7segments_115.bin", LFS_O_RDONLY) >= 0) {
    filesystem.FileClose(&f);
    font_segment115 = lv_font_load("F:/fonts/7segments_115.bin");
  }

  // A load can fail even when the file exists (heap exhaustion,
  // doc/log/2026-08-10). Fall back to built-in fonts: wrong-sized but
  // readable, instead of blank or garbage glyphs. The destructor must
  // not free the built-ins.
  if (font_dot40 == nullptr) {
    font_dot40 = &jetbrains_mono_bold_20;
  }
  if (font_segment40 == nullptr) {
    font_segment40 = &jetbrains_mono_bold_20;
  }
  if (font_segment115 == nullptr) {
    font_segment115 = &jetbrains_mono_extrabold_compressed;
  }

  label_battery_value = lv_label_create(lv_scr_act(), nullptr);
  lv_obj_align(label_battery_value, lv_scr_act(), LV_ALIGN_IN_TOP_RIGHT, 0, 0);
  lv_obj_set_style_local_text_color(label_battery_value, LV_LABEL_PART_MAIN, LV_STATE_DEFAULT, color_text);
  lv_label_set_text_static(label_battery_value, "00%");

  batteryIcon.Create(lv_scr_act());
  batteryIcon.SetColor(color_text);
  lv_obj_align(batteryIcon.GetObject(), label_battery_value, LV_ALIGN_OUT_LEFT_MID, -5, 0);

  batteryPlug = lv_label_create(lv_scr_act(), nullptr);
  lv_obj_set_style_local_text_color(batteryPlug, LV_LABEL_PART_MAIN, LV_STATE_DEFAULT, color_text);
  lv_label_set_text_static(batteryPlug, Symbols::plug);
  lv_obj_align(batteryPlug, batteryIcon.GetObject(), LV_ALIGN_OUT_LEFT_MID, -5, 0);

  bleIcon = lv_label_create(lv_scr_act(), nullptr);
  lv_obj_set_style_local_text_color(bleIcon, LV_LABEL_PART_MAIN, LV_STATE_DEFAULT, color_text);
  lv_label_set_text_static(bleIcon, Symbols::bluetooth);
  lv_obj_align(bleIcon, batteryPlug, LV_ALIGN_OUT_LEFT_MID, -5, 0);

  notificationIcon = lv_label_create(lv_scr_act(), nullptr);
  lv_obj_set_style_local_text_color(notificationIcon, LV_LABEL_PART_MAIN, LV_STATE_DEFAULT, color_text);
  lv_label_set_text_static(notificationIcon, NotificationIcon::GetIcon(false));
  lv_obj_align(notificationIcon, bleIcon, LV_ALIGN_OUT_LEFT_MID, -5, 0);

  label_day_of_week = lv_label_create(lv_scr_act(), nullptr);
  lv_obj_align(label_day_of_week, lv_scr_act(), LV_ALIGN_IN_TOP_LEFT, 10, 64);
  lv_obj_set_style_local_text_color(label_day_of_week, LV_LABEL_PART_MAIN, LV_STATE_DEFAULT, color_text);
  lv_obj_set_style_local_text_font(label_day_of_week, LV_LABEL_PART_MAIN, LV_STATE_DEFAULT, font_dot40);
  lv_label_set_text_static(label_day_of_week, "SUN");

  label_week_number = lv_label_create(lv_scr_act(), nullptr);
  lv_obj_align(label_week_number, lv_scr_act(), LV_ALIGN_IN_TOP_LEFT, 5, 22);
  lv_obj_set_style_local_text_color(label_week_number, LV_LABEL_PART_MAIN, LV_STATE_DEFAULT, color_text);
  lv_obj_set_style_local_text_font(label_week_number, LV_LABEL_PART_MAIN, LV_STATE_DEFAULT, font_dot40);
  lv_label_set_text_static(label_week_number, "WK26");

  label_day_of_year = lv_label_create(lv_scr_act(), nullptr);
  lv_obj_align(label_day_of_year, lv_scr_act(), LV_ALIGN_IN_TOP_LEFT, 100, 30);
  lv_obj_set_style_local_text_color(label_day_of_year, LV_LABEL_PART_MAIN, LV_STATE_DEFAULT, color_text);
  lv_obj_set_style_local_text_font(label_day_of_year, LV_LABEL_PART_MAIN, LV_STATE_DEFAULT, font_segment40);
  lv_label_set_text_static(label_day_of_year, "181-184");

  lv_style_init(&style_line);
  lv_style_set_line_width(&style_line, LV_STATE_DEFAULT, 2);
  lv_style_set_line_color(&style_line, LV_STATE_DEFAULT, color_text);
  lv_style_set_line_rounded(&style_line, LV_STATE_DEFAULT, true);

  lv_style_init(&style_border);
  lv_style_set_line_width(&style_border, LV_STATE_DEFAULT, 6);
  lv_style_set_line_color(&style_border, LV_STATE_DEFAULT, color_text);
  lv_style_set_line_rounded(&style_border, LV_STATE_DEFAULT, true);

  line_icons = lv_line_create(lv_scr_act(), nullptr);
  lv_line_set_points(line_icons, line_icons_points, 3);
  lv_obj_add_style(line_icons, LV_LINE_PART_MAIN, &style_line);
  lv_obj_align(line_icons, nullptr, LV_ALIGN_IN_TOP_RIGHT, -10, 18);

  line_day_of_week_number = lv_line_create(lv_scr_act(), nullptr);
  lv_line_set_points(line_day_of_week_number, line_day_of_week_number_points, 4);
  lv_obj_add_style(line_day_of_week_number, LV_LINE_PART_MAIN, &style_border);
  lv_obj_align(line_day_of_week_number, nullptr, LV_ALIGN_IN_TOP_LEFT, 0, 8);

  line_day_of_year = lv_line_create(lv_scr_act(), nullptr);
  lv_line_set_points(line_day_of_year, line_day_of_year_points, 3);
  lv_obj_add_style(line_day_of_year, LV_LINE_PART_MAIN, &style_line);
  lv_obj_align(line_day_of_year, nullptr, LV_ALIGN_IN_TOP_RIGHT, 0, 60);

  label_date = lv_label_create(lv_scr_act(), nullptr);
  lv_obj_align(label_date, lv_scr_act(), LV_ALIGN_IN_TOP_LEFT, 100, 70);
  lv_obj_set_style_local_text_color(label_date, LV_LABEL_PART_MAIN, LV_STATE_DEFAULT, color_text);
  lv_obj_set_style_local_text_font(label_date, LV_LABEL_PART_MAIN, LV_STATE_DEFAULT, font_segment40);
  lv_label_set_text_static(label_date, "6-30");

  line_date = lv_line_create(lv_scr_act(), nullptr);
  lv_line_set_points(line_date, line_date_points, 3);
  lv_obj_add_style(line_date, LV_LINE_PART_MAIN, &style_line);
  lv_obj_align(line_date, nullptr, LV_ALIGN_IN_TOP_RIGHT, 0, 100);

  label_time = lv_label_create(lv_scr_act(), nullptr);
  lv_obj_set_style_local_text_color(label_time, LV_LABEL_PART_MAIN, LV_STATE_DEFAULT, color_text);
  lv_obj_set_style_local_text_font(label_time, LV_LABEL_PART_MAIN, LV_STATE_DEFAULT, font_segment115);
  lv_obj_align(label_time, lv_scr_act(), LV_ALIGN_CENTER, 0, 40);

  line_time = lv_line_create(lv_scr_act(), nullptr);
  lv_line_set_points(line_time, line_time_points, 3);
  lv_obj_add_style(line_time, LV_LINE_PART_MAIN, &style_line);
  lv_obj_align(line_time, nullptr, LV_ALIGN_IN_BOTTOM_RIGHT, 0, -25);

  label_time_ampm = lv_label_create(lv_scr_act(), nullptr);
  lv_obj_set_style_local_text_color(label_time_ampm, LV_LABEL_PART_MAIN, LV_STATE_DEFAULT, color_text);
  lv_label_set_text_static(label_time_ampm, "");
  lv_obj_align(label_time_ampm, lv_scr_act(), LV_ALIGN_IN_LEFT_MID, 5, -5);

  backgroundLabel = lv_label_create(lv_scr_act(), nullptr);
  lv_obj_set_click(backgroundLabel, true);
  lv_label_set_long_mode(backgroundLabel, LV_LABEL_LONG_CROP);
  lv_obj_set_size(backgroundLabel, 240, 240);
  lv_obj_set_pos(backgroundLabel, 0, 0);
  lv_label_set_text_static(backgroundLabel, "");

  heartbeatIcon = lv_label_create(lv_scr_act(), nullptr);
  lv_label_set_text_static(heartbeatIcon, Symbols::heartBeat);
  lv_obj_set_style_local_text_color(heartbeatIcon, LV_LABEL_PART_MAIN, LV_STATE_DEFAULT, color_text);
  lv_obj_align(heartbeatIcon, lv_scr_act(), LV_ALIGN_IN_BOTTOM_LEFT, 5, -2);

  heartbeatValue = lv_label_create(lv_scr_act(), nullptr);
  lv_obj_set_style_local_text_color(heartbeatValue, LV_LABEL_PART_MAIN, LV_STATE_DEFAULT, color_text);
  lv_label_set_text_static(heartbeatValue, "");
  lv_obj_align(heartbeatValue, heartbeatIcon, LV_ALIGN_OUT_RIGHT_MID, 5, 0);

  alarmIcon = lv_label_create(lv_scr_act(), nullptr);
  lv_obj_set_style_local_text_color(alarmIcon, LV_LABEL_PART_MAIN, LV_STATE_DEFAULT, color_text);
  lv_label_set_text_static(alarmIcon, "");
  lv_obj_align(alarmIcon, heartbeatIcon, LV_ALIGN_OUT_RIGHT_MID, 5, 0);

  // Same spot as the bell; shown instead of it when a Hub event wins the
  // corner. The palette never changes, the rows are copied in per event.
  lv_color32_t palette[2];
  palette[0].full = 0; // alpha 0: unset pixels let the face show through
  palette[1].full = lv_color_to32(color_text);
  std::memcpy(eventIconData.data(), palette, sizeof(palette));
  eventIcon = lv_img_create(lv_scr_act(), nullptr);
  lv_obj_set_hidden(eventIcon, true);
  lv_obj_align(eventIcon, heartbeatIcon, LV_ALIGN_OUT_RIGHT_MID, 5, 0);

  alarmValue = lv_label_create(lv_scr_act(), nullptr);
  lv_obj_set_style_local_text_color(alarmValue, LV_LABEL_PART_MAIN, LV_STATE_DEFAULT, color_text);
  lv_label_set_text_static(alarmValue, "");
  lv_obj_align(alarmValue, alarmIcon, LV_ALIGN_OUT_RIGHT_MID, 2, 0);

  stepValue = lv_label_create(lv_scr_act(), nullptr);
  lv_obj_set_style_local_text_color(stepValue, LV_LABEL_PART_MAIN, LV_STATE_DEFAULT, color_text);
  lv_label_set_text_static(stepValue, "0");
  lv_obj_align(stepValue, lv_scr_act(), LV_ALIGN_IN_BOTTOM_RIGHT, -5, -2);

  stepIcon = lv_label_create(lv_scr_act(), nullptr);
  lv_obj_set_style_local_text_color(stepIcon, LV_LABEL_PART_MAIN, LV_STATE_DEFAULT, color_text);
  lv_label_set_text_static(stepIcon, Symbols::shoe);
  lv_obj_align(stepIcon, stepValue, LV_ALIGN_OUT_LEFT_MID, -5, 0);

  taskRefresh = lv_task_create(RefreshTaskCallback, LV_DISP_DEF_REFR_PERIOD, LV_TASK_PRIO_MID, this);
  Refresh();
}

WatchFaceCasioStyleG7710::~WatchFaceCasioStyleG7710() {
  lv_task_del(taskRefresh);

  lv_style_reset(&style_line);
  lv_style_reset(&style_border);

  if (font_dot40 != nullptr && font_dot40 != &jetbrains_mono_bold_20) {
    lv_font_free(font_dot40);
  }

  if (font_segment40 != nullptr && font_segment40 != &jetbrains_mono_bold_20) {
    lv_font_free(font_segment40);
  }

  if (font_segment115 != nullptr && font_segment115 != &jetbrains_mono_extrabold_compressed) {
    lv_font_free(font_segment115);
  }

  // The image cache matches by descriptor address; drop the entry before
  // this face's memory can be reused by another image's descriptor.
  lv_img_cache_invalidate_src(&eventIconDescriptor);

  lv_obj_clean(lv_scr_act());
}

void WatchFaceCasioStyleG7710::Refresh() {
  powerPresent = batteryController.IsPowerPresent();
  if (powerPresent.IsUpdated()) {
    lv_label_set_text_static(batteryPlug, BatteryIcon::GetPlugIcon(powerPresent.Get()));
  }

  batteryPercentRemaining = batteryController.PercentRemaining();
  if (batteryPercentRemaining.IsUpdated()) {
    auto batteryPercent = batteryPercentRemaining.Get();
    batteryIcon.SetBatteryPercentage(batteryPercent);
    lv_label_set_text_fmt(label_battery_value, "%d%%", batteryPercent);
  }

  bleState = bleController.IsConnected();
  bleRadioEnabled = bleController.IsRadioEnabled();
  if (bleState.IsUpdated() || bleRadioEnabled.IsUpdated()) {
    lv_label_set_text_static(bleIcon, BleIcon::GetIcon(bleState.Get()));
  }
  lv_obj_realign(label_battery_value);
  lv_obj_realign(batteryIcon.GetObject());
  lv_obj_realign(batteryPlug);
  lv_obj_realign(bleIcon);
  lv_obj_realign(notificationIcon);

  notificationState = notificatioManager.AreNewNotificationsAvailable();
  notificationsPresent = !notificatioManager.IsEmpty();
  if (notificationState.IsUpdated() || notificationsPresent.IsUpdated()) {
    // Three states: new notifications pop in the face color, merely
    // stored (read) ones show a dim gray "i", none hides it.
    if (notificationState.Get()) {
      lv_obj_set_style_local_text_color(notificationIcon, LV_LABEL_PART_MAIN, LV_STATE_DEFAULT, color_text);
    } else {
      lv_obj_set_style_local_text_color(notificationIcon, LV_LABEL_PART_MAIN, LV_STATE_DEFAULT, Colors::gray);
    }
    lv_label_set_text_static(notificationIcon, NotificationIcon::GetIcon(notificationState.Get() || notificationsPresent.Get()));
  }

  currentDateTime = std::chrono::time_point_cast<std::chrono::minutes>(dateTimeController.CurrentDateTime());
  if (currentDateTime.IsUpdated()) {
    uint8_t hour = dateTimeController.Hours();
    uint8_t minute = dateTimeController.Minutes();

    if (settingsController.GetClockType() == Controllers::Settings::ClockType::H12) {
      char ampmChar[2] = "A";
      if (hour == 0) {
        hour = 12;
      } else if (hour == 12) {
        ampmChar[0] = 'P';
      } else if (hour > 12) {
        hour = hour - 12;
        ampmChar[0] = 'P';
      }
      lv_label_set_text(label_time_ampm, ampmChar);
      lv_label_set_text_fmt(label_time, "%2d:%02d", hour, minute);
    } else {
      lv_label_set_text_fmt(label_time, "%02d:%02d", hour, minute);
    }
    lv_obj_realign(label_time);

    currentDate = std::chrono::time_point_cast<std::chrono::days>(currentDateTime.Get());
    if (currentDate.IsUpdated()) {
      const char* weekNumberFormat = "%V";

      uint16_t year = dateTimeController.Year();
      Controllers::DateTime::Months month = dateTimeController.Month();
      uint8_t day = dateTimeController.Day();
      int dayOfYear = dateTimeController.DayOfYear();
      if (settingsController.GetClockType() == Controllers::Settings::ClockType::H24) {
        // 24h mode: ddmmyyyy, first DOW=Monday;
        lv_label_set_text_fmt(label_date, "%3d-%2d", day, month);
        weekNumberFormat = "%V"; // Replaced by the week number of the year (Monday as the first day of the week) as a decimal number
                                 // [01,53]. If the week containing 1 January has four or more days in the new year, then it is considered
                                 // week 1. Otherwise, it is the last week of the previous year, and the next week is week 1. Both January
                                 // 4th and the first Thursday of January are always in week 1. [ tm_year, tm_wday, tm_yday]
      } else {
        // 12h mode: mmddyyyy, first DOW=Sunday;
        lv_label_set_text_fmt(label_date, "%3d-%2d", month, day);
        weekNumberFormat = "%U"; // Replaced by the week number of the year as a decimal number [00,53]. The first Sunday of January is the
                                 // first day of week 1; days in the new year before this are in week 0. [ tm_year, tm_wday, tm_yday]
      }

      time_t ttTime =
        std::chrono::system_clock::to_time_t(std::chrono::time_point_cast<std::chrono::system_clock::duration>(currentDateTime.Get()));
      tm* tmTime = std::localtime(&ttTime);

      // TODO: When we start using C++20, use std::chrono::year::is_leap
      int daysInCurrentYear = (year % 4 == 0 && year % 100 != 0) || year % 400 == 0 ? 366 : 365;
      uint16_t daysTillEndOfYearNumber = daysInCurrentYear - dayOfYear;

      char buffer[8];
      strftime(buffer, 8, weekNumberFormat, tmTime);
      uint8_t weekNumber = atoi(buffer);

      lv_label_set_text_fmt(label_day_of_week, "%s", dateTimeController.DayOfWeekShortToString());
      lv_label_set_text_fmt(label_day_of_year, "%3d-%3d", dayOfYear, daysTillEndOfYearNumber);
      lv_label_set_text_fmt(label_week_number, "WK%02d", weekNumber);

      lv_obj_realign(label_day_of_week);
      lv_obj_realign(label_day_of_year);
      lv_obj_realign(label_week_number);
      lv_obj_realign(label_date);
    }
  }

  heartbeat = heartRateController.HeartRate();
  heartbeatRunning = heartRateController.State() != Controllers::HeartRateController::States::Stopped;
  lockedState = settingsController.IsLocked();
  if (heartbeat.IsUpdated() || heartbeatRunning.IsUpdated() || lockedState.IsUpdated()) {
    // The wrist-raise lock indicator borrows the heart-rate slot: it wins
    // while locked, and the icon must be restored on unlock (the ctor only
    // sets it once).
    if (lockedState.Get()) {
      lv_label_set_text_static(heartbeatIcon, Symbols::lock);
      lv_obj_set_style_local_text_color(heartbeatIcon, LV_LABEL_PART_MAIN, LV_STATE_DEFAULT, color_text);
      lv_label_set_text_static(heartbeatValue, "");
    } else {
      lv_label_set_text_static(heartbeatIcon, Symbols::heartBeat);
      if (heartbeatRunning.Get()) {
        lv_obj_set_style_local_text_color(heartbeatIcon, LV_LABEL_PART_MAIN, LV_STATE_DEFAULT, color_text);
        lv_label_set_text_fmt(heartbeatValue, "%d", heartbeat.Get());
      } else {
        lv_obj_set_style_local_text_color(heartbeatIcon, LV_LABEL_PART_MAIN, LV_STATE_DEFAULT, lv_color_hex(0x1B1B1B));
        lv_label_set_text_static(heartbeatValue, "");
      }
    }

    lv_obj_realign(heartbeatIcon);
    lv_obj_realign(heartbeatValue);
  }

  // Next-event corner: icon + HH:MM right of the heart-rate slot for the
  // sooner of the watch's alarm and the soonest Hub event, or without
  // either a Hub text and its icon (pinetime-hacks doc/DESIGN-hub.md). The
  // heart-rate value owns the spot while it is displayed; the corner yields
  // to it.
  const bool heartRateValueShown = heartbeatRunning.Get() && !lockedState.Get();
  std::optional<Controllers::HubService::Event> event;
  uint32_t nowUtcSeconds = 0;
  if (!heartRateValueShown && hubService != nullptr) {
    nowUtcSeconds = NowUtcSeconds();
    event = hubService->Soonest(nowUtcSeconds);
  }
  CornerContent nextContent = heartRateValueShown ? CornerContent {} : TimedCornerContent(event, nowUtcSeconds);
  if (!heartRateValueShown && hubService != nullptr && nextContent.kind == CornerKind::None) {
    event = hubService->TopText(nowUtcSeconds);
    if (event.has_value()) {
      nextContent = {CornerKind::Text, event->sourceId, 0, event->generation};
    }
  }
  cornerContent = nextContent;
  if (cornerContent.IsUpdated()) {
    PaintCorner(cornerContent.Get(), event);
  }

  stepCount = motionController.NbSteps();
  if (stepCount.IsUpdated()) {
    lv_label_set_text_fmt(stepValue, "%lu", stepCount.Get());
    lv_obj_realign(stepValue);
    lv_obj_realign(stepIcon);
  }
}

// Each candidate counts only within the window; the sooner wins, and on a
// tie the alarm keeps the spot.
WatchFaceCasioStyleG7710::CornerContent
WatchFaceCasioStyleG7710::TimedCornerContent(const std::optional<Controllers::HubService::Event>& event, uint32_t nowUtcSeconds) const {
  CornerContent content {};
  uint32_t secondsToContent = 0;
  if (alarmController.IsEnabled()) {
    const uint32_t secondsToAlarm = alarmController.SecondsToAlarm();
    if (secondsToAlarm <= cornerWindowSeconds) {
      content = {CornerKind::Alarm, 0, static_cast<uint16_t>(alarmController.Hours() * 60 + alarmController.Minutes()), 0};
      secondsToContent = secondsToAlarm;
    }
  }
  if (!event.has_value()) {
    return content;
  }
  // Soonest() returns only events after nowUtcSeconds, so this cannot wrap.
  const uint32_t secondsToEvent = event->utcSeconds - nowUtcSeconds;
  if (secondsToEvent <= cornerWindowSeconds && (content.kind == CornerKind::None || secondsToEvent < secondsToContent)) {
    content = {CornerKind::Event, event->sourceId, LocalMinutesOfDay(event->utcSeconds), event->generation};
  }
  return content;
}

void WatchFaceCasioStyleG7710::PaintCorner(const CornerContent& content, const std::optional<Controllers::HubService::Event>& event) {
  lv_obj_t* valueAnchor = alarmIcon;
  if ((content.kind == CornerKind::Event || content.kind == CornerKind::Text) && event.has_value()) {
    lv_label_set_text_static(alarmIcon, "");
    ShowEventIcon(*event);
    valueAnchor = eventIcon;
  } else {
    lv_obj_set_hidden(eventIcon, true);
    lv_label_set_text_static(alarmIcon, content.kind == CornerKind::Alarm ? Symbols::bell : "");
  }
  if (content.kind == CornerKind::None) {
    lv_label_set_text_static(alarmValue, "");
  } else if (content.kind == CornerKind::Text && event.has_value()) {
    // Not the static variant: the event is gone after this refresh.
    lv_label_set_text(alarmValue, event->text.data());
  } else {
    lv_label_set_text_fmt(alarmValue, "%02d:%02d", content.minutesOfDay / 60, content.minutesOfDay % 60);
  }
  lv_obj_realign(alarmIcon);
  lv_obj_align(alarmValue, valueAnchor, LV_ALIGN_OUT_RIGHT_MID, 2, 0);
}

// The image cache keeps the decoded palette and size per descriptor address,
// so the entry must go before the same descriptor shows a different icon.
void WatchFaceCasioStyleG7710::ShowEventIcon(const Controllers::HubService::Event& event) {
  const uint16_t bitmapSize = Controllers::HubService::BitmapSize(event.width, event.height);
  std::memcpy(eventIconData.data() + eventIconPaletteSize, event.bitmap.data(), bitmapSize);
  eventIconDescriptor.header.cf = LV_IMG_CF_INDEXED_1BIT;
  eventIconDescriptor.header.w = event.width;
  eventIconDescriptor.header.h = event.height;
  eventIconDescriptor.data_size = eventIconPaletteSize + bitmapSize;
  eventIconDescriptor.data = eventIconData.data();
  lv_img_cache_invalidate_src(&eventIconDescriptor);
  lv_img_set_src(eventIcon, &eventIconDescriptor);
  lv_obj_set_hidden(eventIcon, false);
  lv_obj_realign(eventIcon);
}

// 24 h local time regardless of the clock setting, like the alarm's HH:MM.
uint16_t WatchFaceCasioStyleG7710::LocalMinutesOfDay(uint32_t utcSeconds) const {
  const int64_t localSeconds = static_cast<int64_t>(utcSeconds) + dateTimeController.UtcOffset() * 15 * 60;
  return static_cast<uint16_t>(localSeconds / 60 % (24 * 60));
}

uint32_t WatchFaceCasioStyleG7710::NowUtcSeconds() const {
  return static_cast<uint32_t>(
    std::chrono::duration_cast<std::chrono::seconds>(dateTimeController.UTCDateTime().time_since_epoch()).count());
}

bool WatchFaceCasioStyleG7710::IsAvailable(Pinetime::Controllers::FS& filesystem) {
  lfs_file file = {};

  if (filesystem.FileOpen(&file, "/fonts/lv_font_dots_40.bin", LFS_O_RDONLY) < 0) {
    return false;
  }

  filesystem.FileClose(&file);
  if (filesystem.FileOpen(&file, "/fonts/7segments_40.bin", LFS_O_RDONLY) < 0) {
    return false;
  }

  filesystem.FileClose(&file);
  if (filesystem.FileOpen(&file, "/fonts/7segments_115.bin", LFS_O_RDONLY) < 0) {
    return false;
  }

  filesystem.FileClose(&file);
  return true;
}
