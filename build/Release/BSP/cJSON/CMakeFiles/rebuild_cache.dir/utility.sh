set -e

cd /c/Users/admin/Desktop/Project/charge_zhenyuan/code/Mini/build/Release/BSP/cJSON
/usr/bin/cmake.exe --regenerate-during-build -S$(CMAKE_SOURCE_DIR) -B$(CMAKE_BINARY_DIR)
