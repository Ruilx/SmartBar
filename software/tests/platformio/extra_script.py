Import("env")

pioenv = env.subst("$PIOENV")
if pioenv.startswith("genericCH582F-test-"):
    env.Append(CPPPATH=[
        "$PROJECT_DIR/tests/board",
        "$PROJECT_DIR/src",
    ])
    env.BuildSources(
        "$BUILD_DIR/tests-board",
        "$PROJECT_DIR/tests/board",
    )
    env.BuildSources(
        "$BUILD_DIR/src-bsp",
        "$PROJECT_DIR/src/bsp",
        "-<*> +<spi_bus.c> +<flash_w25q.c>",
    )
