// CTest runs Windows tests in the writable build directory.
#ifdef _WIN32
#define NC_TEST_DIR ""
#else
#define NC_TEST_DIR "/tmp/"
#endif
