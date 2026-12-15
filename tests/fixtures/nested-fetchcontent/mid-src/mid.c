/* The pinned cJSON 1.7.19 API. Keep this fixture free of transitive includes. */
extern const char *cJSON_Version(void);
const char *mid_version(void) { return cJSON_Version(); }
