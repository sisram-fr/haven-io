# haven-io: silences one known warning in third-party code (PlatformIO "post:" script).
# AsyncMqttClient still calls AsyncClient::close(bool), marked deprecated by AsyncTCP 3.x;
# that function only calls close(), so the warning is harmless. Our own code keeps
# every warning (-Wall -Wextra in build_src_flags).
Import("env")  # noqa: F821 (provided by PlatformIO)

for builder in env.GetLibBuilders():  # noqa: F821
    if builder.name.startswith("AsyncMqttClient"):
        builder.env.Append(CCFLAGS=["-Wno-deprecated-declarations"])
