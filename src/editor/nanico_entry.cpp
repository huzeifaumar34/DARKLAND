#define main nanico_main
#include "nanico.cpp"
#undef main
extern "C" int dl_nanico(int argc, char **argv) { return nanico_main(argc, argv); }
