# Contributing

1. Keep the C core modular and use public interfaces under include/darkland.
2. Prefer C17 and POSIX APIs available at the minimum Android API level.
3. Never pass user input to system() or sh -c.
4. Keep input and memory bounds explicit.
5. Add tests for every parser, process or built-in change.
6. Run cmake --build build and ctest --test-dir build --output-on-failure before submitting.
7. Document platform-specific restrictions and behavior.
8. Do not commit signing keys, tokens, local SDK paths or generated build directories.
