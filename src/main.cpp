// Bootstrap: init the app, then run it with the serial console.

#include <Arduino.h>

#include "AppDefault.h"
#include "app/App.h"
#include "app/AppConsole.h"

void setup()
{
  Serial.begin(APP_SERIAL_BAUD);
  delay(200);
  Serial.printf("\nOutdoor AQI monitor %s\n", APP_FW_VERSION);

  app_err_t err = app_init();
  if (err != APP_OK)
    Serial.printf("app_init returned %d, continuing\n", err);

  console_help();
}

void loop()
{
  app_run();
  console_run();
  delay(APP_LOOP_DELAY_MS);
}
