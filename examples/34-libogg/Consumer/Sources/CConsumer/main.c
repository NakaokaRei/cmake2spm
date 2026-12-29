#include <ogg/ogg.h>
int main(void) {
    oggpack_buffer writer, reader;
    oggpack_writeinit(&writer);
    oggpack_write(&writer, 5, 3);
    oggpack_write(&writer, 291, 9);
    oggpack_write(&writer, 65535, 16);
    long bytes = oggpack_bytes(&writer);
    oggpack_readinit(&reader, oggpack_get_buffer(&writer), (int)bytes);
    int good = bytes == 4 && oggpack_read(&reader, 3) == 5 && oggpack_read(&reader, 9) == 291 && oggpack_read(&reader, 16) == 65535;
    oggpack_writeclear(&writer);
    return !good;
}
