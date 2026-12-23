# What Kannu's Android app is built and tested with: the JDK, the Android SDK and the emulator
# with one system image, Android 17 without Google's services. container/run.sh builds and runs it.
FROM eclipse-temurin:21-jdk-noble@sha256:94b1944cddd1829ecf6adec6f7b0dd9eb8727320d91309cf053ee9429baf5630

# The libraries the emulator loads, also without a window.
RUN apt-get update && apt-get install -y --no-install-recommends \
      unzip libasound2t64 libdbus-1-3 libfontconfig1 libgl1 libglib2.0-0t64 libnss3 libpulse0 \
      libx11-xcb1 libxcb-cursor0 libxcomposite1 libxcursor1 libxdamage1 libxi6 libxkbcommon-x11-0 \
      libxkbfile1 libxrandr2 libxtst6 \
    && rm -rf /var/lib/apt/lists/*

ENV ANDROID_HOME=/opt/android-sdk
ENV PATH="${ANDROID_HOME}/cmdline-tools/24.0/bin:${ANDROID_HOME}/platform-tools:${ANDROID_HOME}/emulator:${PATH}"

# Checked in a step of its own: Docker without BuildKit ignores ADD's --checksum.
ADD https://dl.google.com/android/repository/commandlinetools-linux-17093898_latest.zip /tmp/tools.zip
RUN echo "c71a5ad028f8cd0ed744b0876beb0007f93d082a7ba3e215685bb2b6420da9d3  /tmp/tools.zip" \
      | sha256sum --check --strict \
    && mkdir -p "${ANDROID_HOME}/cmdline-tools" \
    && unzip -q /tmp/tools.zip -d /tmp/tools \
    && mv /tmp/tools/cmdline-tools "${ANDROID_HOME}/cmdline-tools/24.0" \
    && rm -r /tmp/tools /tmp/tools.zip

RUN yes | sdkmanager --licenses > /dev/null \
    && sdkmanager --install platform-tools "platforms;android-37.1" "build-tools;36.0.0" > /dev/null
RUN sdkmanager --install emulator "system-images;android-37.2;default;x86_64" > /dev/null
