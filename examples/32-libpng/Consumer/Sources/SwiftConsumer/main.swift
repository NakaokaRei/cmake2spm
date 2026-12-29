import PNG

// A synthetic 1x1 RGBA PNG, not a downloaded image.
let encoded: [UInt8] = [
    137, 80, 78, 71, 13, 10, 26, 10, 0, 0, 0, 13, 73, 72, 68, 82,
    0, 0, 0, 1, 0, 0, 0, 1, 8, 6, 0, 0, 0, 31, 21, 196,
    137, 0, 0, 0, 13, 73, 68, 65, 84, 120, 156, 99, 208, 18, 76, 254,
    15, 0, 2, 165, 1, 158, 31, 247, 199, 248, 0, 0, 0, 0, 73, 69,
    78, 68, 174, 66, 96, 130,
]
var image = png_image()
image.version = UInt32(PNG_IMAGE_VERSION)
var decoded = [UInt8](repeating: 0, count: 4)
encoded.withUnsafeBytes { bytes in
    precondition(png_image_begin_read_from_memory(&image, bytes.baseAddress, bytes.count) != 0)
    defer { png_image_free(&image) }
    precondition(image.width == 1 && image.height == 1)
    image.format = 3 // PNG_FORMAT_RGBA = COLOR | ALPHA, each component is 8-bit.
    let result = decoded.withUnsafeMutableBytes { pixels in
        png_image_finish_read(&image, nil, pixels.baseAddress, 0, nil)
    }
    precondition(result != 0)
}
precondition(decoded == [42, 17, 99, 255])
