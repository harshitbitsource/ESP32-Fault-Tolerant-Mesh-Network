#include "mesh_network.h"
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

extern "C" void app_main() {
    MeshNetwork mesh;
    mesh.start();

    while (true) {
        vTaskDelay(pdMS_TO_TICKS(10000));
    }
}
