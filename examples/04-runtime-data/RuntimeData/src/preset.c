#include "preset.h"

#include <stdio.h>
#include <stdlib.h>

int runtime_data_read_preset(const char *path) {
    FILE *file = fopen(path, "r");
    if (!file) return -1;
    char line[32];
    const int read = fgets(line, sizeof line, file) != NULL;
    fclose(file);
    if (!read) return -1;

    char *end = NULL;
    const long value = strtol(line, &end, 10);
    if (end == line || (*end != '\n' && *end != '\0') || value < 0 || value > 999)
        return -1;
    return (int)value;
}
