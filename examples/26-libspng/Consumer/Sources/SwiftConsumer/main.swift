import spng_static

// A synthetic 1x1 RGBA PNG, encoded independently of libspng.
let png: [UInt8] = [
    137, 80, 78, 71, 13, 10, 26, 10, 0, 0, 0, 13, 73, 72, 68, 82,
    0, 0, 0, 1, 0, 0, 0, 1, 8, 6, 0, 0, 0, 31, 21, 196,
    137, 0, 0, 0, 13, 73, 68, 65, 84, 120, 156, 99, 16, 50, 9, 251,
    15, 0, 2, 148, 1, 156, 29, 91, 70, 95, 0, 0, 0, 0, 73, 69,
    78, 68, 174, 66, 96, 130
]
let rgba8: Int32 = 1 // SPNG_FMT_RGBA8, the format accepted by the C API.
guard let decoder = spng_ctx_new(0) else { fatalError("PNG context failed") }
defer { spng_ctx_free(decoder) }

png.withUnsafeBytes { input in
    precondition(spng_set_png_buffer(decoder, input.baseAddress, input.count) == 0)
    var size = 0
    precondition(spng_decoded_image_size(decoder, rgba8, &size) == 0 && size == 4)
    var pixel = [UInt8](repeating: 0, count: size)
    let status = pixel.withUnsafeMutableBytes { output in
        spng_decode_image(decoder, output.baseAddress, output.count, rgba8, 0)
    }
    precondition(status == 0 && pixel == [18, 52, 86, 255])
}
