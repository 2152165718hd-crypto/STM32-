#ifndef CONFIG_CODEC_H
#define CONFIG_CODEC_H
#include "Common/monitor_types.h"
#define CONFIG_FIELD_COUNT 17U
extern const char *const Config_FieldNames[CONFIG_FIELD_COUNT];
int32_t Config_GetField(const AppConfig *config,uint8_t field);
void Config_SetField(AppConfig *config,uint8_t field,int32_t value);
/* Parse a bounded flat OneJSON params object. On failure the output is untouched. */
uint8_t Config_ParseParams(const char *json,uint16_t length,const AppConfig *base,AppConfig *output);
uint8_t Config_ParseMute(const char *json,uint16_t length,uint8_t *muted);
#endif
