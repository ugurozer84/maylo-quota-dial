#pragma once
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

class VoicePriority {
 public:
  void applyIfReady(bool ready) {
    if(!ready || attempted_)return;
    attempted_=true;
#if INCLUDE_xTaskGetHandle && INCLUDE_vTaskPrioritySet
    // Arduino-ESP32 3.3.12 ESP_SR esp32-hal-sr.c: detection is priority
    // 5 on core 1, the Arduino renderer's core. Its I2S feed and event
    // handler are left at their vendor priorities to avoid dropping audio.
    TaskHandle_t detect=xTaskGetHandle("SR Detect Task");
    TaskHandle_t ui=xTaskGetCurrentTaskHandle();
    if(!detect || !ui || detect==ui){missing_=true;return;}
    originalDetect_=uxTaskPriorityGet(detect);
    originalUi_=uxTaskPriorityGet(ui);
    vTaskPrioritySet(detect,2);
    vTaskPrioritySet(ui,3);
    tuned_=uxTaskPriorityGet(detect)==2 && uxTaskPriorityGet(ui)==3;
#else
    missing_=true;
#endif
  }
  const char* label() const {
    return tuned_?"UI 3 / SR detect 2 / feed unchanged":missing_?"task not found or API disabled":"untuned";
  }
  unsigned originalDetect() const {return originalDetect_;}
  unsigned originalUi() const {return originalUi_;}
 private:
  bool attempted_=false,tuned_=false,missing_=false;
  unsigned originalDetect_=0,originalUi_=0;
};
