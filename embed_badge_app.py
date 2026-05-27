"""PlatformIO pre-build script: embed badge-app/app.py into firmware.

Creates a LittleFS image containing app.py and generates a C header
(include/eeprom_image.h) with the image as a byte array. The image
uses 512-byte blocks matching the Tildagon badge firmware's expectation
for EEPROMs >= 8KB.

On the RP2040, the embedded image is loaded into the EEPROM RAM buffer
on boot. I2C writes from the badge are persisted to flash with a version
hash so that firmware updates replace the app but badge-side customisations
survive reboots.
"""

Import("env")
import os, sys, hashlib

PROJECT_DIR = env.subst("$PROJECT_DIR")
APP_PY = os.path.join(PROJECT_DIR, "badge-app", "app.py")
OUT_HEADER = os.path.join(PROJECT_DIR, "include", "eeprom_image.h")
HASH_FILE = os.path.join(PROJECT_DIR, ".pio", "badge_app.md5")

# LittleFS parameters — badge uses 2**9 = 512 byte blocks for EEPROMs >= 8KB
BLOCK_SIZE = 512
FS_OFFSET = 64
EEPROM_SIZE = 65536
BLOCK_COUNT = (EEPROM_SIZE - FS_OFFSET) // BLOCK_SIZE  # 127


def app_hash():
    if not os.path.exists(APP_PY):
        return None
    with open(APP_PY, "rb") as f:
        return hashlib.md5(f.read()).hexdigest()


def saved_hash():
    try:
        with open(HASH_FILE) as f:
            return f.read().strip()
    except FileNotFoundError:
        return None


def write_empty_header():
    with open(OUT_HEADER, "w") as f:
        f.write("// Auto-generated — no badge app embedded\n")
        f.write("#pragma once\n#include <stdint.h>\n\n")
        f.write("#define EEPROM_IMAGE_SIZE 0\n")
        f.write("#define EEPROM_IMAGE_HASH 0\n")


def write_image_header(image):
    import binascii

    crc = binascii.crc32(image) & 0xFFFFFFFF
    with open(OUT_HEADER, "w") as f:
        f.write("// Auto-generated from badge-app/app.py — do not edit\n")
        f.write("#pragma once\n#include <stdint.h>\n\n")
        f.write("#define EEPROM_IMAGE_SIZE %d\n" % len(image))
        f.write("#define EEPROM_IMAGE_HASH 0x%08XU\n\n" % crc)
        f.write("static const uint8_t eeprom_image[] = {\n")
        for i in range(0, len(image), 16):
            chunk = image[i : i + 16]
            f.write("    " + ", ".join("0x%02x" % b for b in chunk) + ",\n")
        f.write("};\n")
    return crc


# --- Main ---

ah = app_hash()
sh = saved_hash()

if ah == sh and os.path.exists(OUT_HEADER):
    print("[embed_badge_app] app.py unchanged, skipping image generation")
else:
    if ah is None:
        print("[embed_badge_app] No badge-app/app.py found, generating empty header")
        write_empty_header()
        if os.path.exists(HASH_FILE):
            os.remove(HASH_FILE)
    else:
        # Ensure littlefs-python is available
        try:
            from littlefs import LittleFS
        except ImportError:
            import subprocess

            print("[embed_badge_app] Installing littlefs-python...")
            try:
                subprocess.check_call(
                    [sys.executable, "-m", "pip", "install", "littlefs-python"],
                    stdout=subprocess.PIPE,
                    stderr=subprocess.PIPE,
                )
                from littlefs import LittleFS
            except Exception as e:
                print(
                    "[embed_badge_app] WARNING: littlefs-python install failed: %s" % e
                )
                print("[embed_badge_app] Building without embedded badge app")
                write_empty_header()
                env.Exit(0)

        with open(APP_PY, "rb") as f:
            app_data = f.read()

        print(
            "[embed_badge_app] app.py: %d bytes -> LittleFS %d x %d (%d bytes)"
            % (len(app_data), BLOCK_COUNT, BLOCK_SIZE, BLOCK_COUNT * BLOCK_SIZE)
        )

        fs = LittleFS(block_size=BLOCK_SIZE, block_count=BLOCK_COUNT)
        with fs.open("app.py", "wb") as fh:
            fh.write(app_data)

        image = bytes(fs.context.buffer)
        crc = write_image_header(image)

        os.makedirs(os.path.dirname(HASH_FILE), exist_ok=True)
        with open(HASH_FILE, "w") as f:
            f.write(ah)

        print(
            "[embed_badge_app] Generated %d byte image (CRC32: 0x%08X)" % (len(image), crc)
        )
