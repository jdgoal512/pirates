# The Bink stand-in of the Android build (stubs.c): the API of linux/bink/include/bink.h, every call failing
# cleanly until FFmpeg gets an Android build. The game compiles against linux/bink's header either way.
add_library(bink STATIC stubs.c)
target_include_directories(bink PRIVATE ${ROOT}/linux/bink/include)