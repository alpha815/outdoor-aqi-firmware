#include <Arduino.h>

#include "App.h"
#include "AppConfig.h"
#include "AppConsole.h"
#include "AppUplink.h"

static char s_line[160];
static size_t s_len;

static const char *const HELP[] = {
    "m              measure now",
    "h              SHT4x heater pulse",
    "s              status",
    "cfg            show settings",
    "set KEY VALUE  change a setting (VALUE may contain spaces; empty = clear)",
    "save           store settings in flash (applied after reboot)",
    "defaults       reset settings to defaults (then save)",
    "flush          send cached records now",
    "clear          delete cached records",
    "reboot         restart",
    "factory        factory reset: delete stored settings, restart (cache kept)",
    "help           this list",
};

static void cmd_set(char *args)
{
  char *key = args;
  char *value = strchr(args, ' ');
  if (value)
    *value++ = '\0';
  else
    value = (char *)"";

  switch (config_set(key, value))
  {
  case CFG_OK:
    Serial.printf("> %s set (save + reboot to apply)\n", key);
    break;
  case CFG_ERR_CORRECTED:
    Serial.printf("> %s out of range, clamped (see cfg)\n", key);
    break;
  case CFG_ERR_KEY:
    Serial.printf("> unknown key \"%s\" (see cfg)\n", key);
    break;
  default:
    Serial.printf("> invalid value for %s\n", key);
    break;
  }
}

static void execute(char *line)
{
  char *args = strchr(line, ' ');
  if (args)
  {
    *args++ = '\0';
    while (*args == ' ')
      args++;
  }

  if (!strcmp(line, "m"))
  {
    Serial.println("> manual measurement queued");
    app_request_measure();
  }
  else if (!strcmp(line, "h"))
  {
    Serial.println("> heater pulse queued");
    app_request_heater();
  }
  else if (!strcmp(line, "s"))
    app_print_status();
  else if (!strcmp(line, "cfg"))
    config_print();
  else if (!strcmp(line, "set") && args && *args)
    cmd_set(args);
  else if (!strcmp(line, "save"))
    Serial.println(config_save() == CFG_OK ? "> saved, reboot to apply" : "> save FAILED");
  else if (!strcmp(line, "defaults"))
  {
    config_load_defaults();
    Serial.println("> defaults loaded (save + reboot to apply)");
  }
  else if (!strcmp(line, "flush"))
  {
    uplink_flush();
    Serial.println("> cache flush requested");
  }
  else if (!strcmp(line, "clear"))
  {
    uplink_cache_clear();
    Serial.println("> cache clear requested");
  }
  else if (!strcmp(line, "factory"))
  {
    Serial.println("> factory reset");
    app_request_factory_reset();
  }
  else if (!strcmp(line, "reboot"))
  {
    Serial.println("> rebooting");
    Serial.flush();
    ESP.restart();
  }
  else if (!strcmp(line, "help") || !strcmp(line, "?"))
    console_help();
  else
    Serial.printf("> unknown command \"%s\" (help)\n", line);
}

void console_help(void)
{
  Serial.println("commands (type, then Enter):");
  for (size_t i = 0; i < sizeof(HELP) / sizeof(HELP[0]); i++)
    Serial.printf("  %s\n", HELP[i]);
}

void console_run(void)
{
  while (Serial.available() > 0)
  {
    char c = (char)Serial.read();
    if (c == '\r' || c == '\n')
    {
      if (s_len == 0)
        continue;
      Serial.println();
      s_line[s_len] = '\0';
      s_len = 0;
      execute(s_line);
    }
    else if (c == '\b' || c == 0x7F)
    {
      if (s_len)
      {
        s_len--;
        Serial.print("\b \b");
      }
    }
    else if (c >= ' ' && s_len + 1 < sizeof(s_line))
    {
      s_line[s_len++] = c;
      Serial.write(c); // echo
    }
  }
}
