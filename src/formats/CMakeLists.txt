# formats: readers for the original's media and file formats (CD images, ISO9660). Depends on core only.
openA4_add_module(formats
    SOURCES
        src/byte_source.cpp
        src/disc_image.cpp
        src/accred.cpp
        src/adlib_music.cpp
        src/font.cpp
        src/hd_image.cpp
        src/disc_readers.cpp
        src/exe_layout.cpp
        src/fat12.cpp
        src/flic.cpp
        src/iso9660.cpp
        src/indexed_image.cpp
        src/lbm.cpp
        src/mux.cpp
        src/opl2.cpp
        src/pak.cpp
        src/palette.cpp
        src/png.cpp
        src/sprites.cpp
        src/texts.cpp
        src/voc.cpp
        src/wav.cpp
    DEPS oa4::core)
