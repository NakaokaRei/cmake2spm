import ogg
func checkBitPacking() {
    var writer = oggpack_buffer()
    oggpack_writeinit(&writer)
    defer { oggpack_writeclear(&writer) }
    oggpack_write(&writer, 5, 3)
    oggpack_write(&writer, 291, 9)
    oggpack_write(&writer, 65535, 16)
    let count = oggpack_bytes(&writer)
    precondition(count == 4)
    var reader = oggpack_buffer()
    oggpack_readinit(&reader, oggpack_get_buffer(&writer), Int32(count))
    precondition(oggpack_read(&reader, 3) == 5)
    precondition(oggpack_read(&reader, 9) == 291)
    precondition(oggpack_read(&reader, 16) == 65535)
    precondition(oggpack_read(&reader, 5) == -1)
}
checkBitPacking()
