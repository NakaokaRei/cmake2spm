import jpeg_static
import JPEGBridge
precondition(JPEG_LIB_VERSION > 0 && jpeg_quality_scaling(50) == 100)
precondition(jpeg_roundtrip() == 1)
