# La PC de verdad (el Stock de nucleo/ y el servidor de sincronización de comun/) manejada por la entrada
# estándar: la usa la prueba cruzada de Kotlin (CruzadaGestorTest) para comprobar que el celular en Kotlin
# guarda y sincroniza exactamente igual que la PC.
#   cmake -S herramientas/servidor_gestor -B build/servidor_gestor -G Ninja && cmake --build build/servidor_gestor
cmake_minimum_required(VERSION 3.21)
project(servidor_gestor LANGUAGES C CXX)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_AUTOMOC ON)
set(RAIZ "${CMAKE_CURRENT_SOURCE_DIR}/../../..")
find_package(Qt6 REQUIRED COMPONENTS Core Sql Network)
set(COMUN_SINC ON)
add_subdirectory(${RAIZ}/comun comun)
add_executable(servidor_gestor main.cpp
    ${RAIZ}/nucleo/util.cpp ${RAIZ}/nucleo/db.cpp ${RAIZ}/nucleo/db_operaciones.cpp ${RAIZ}/nucleo/db_importacion.cpp
    ${RAIZ}/nucleo/db_sinc.cpp ${RAIZ}/nucleo/sincronizacion.h)
target_include_directories(servidor_gestor PRIVATE ${RAIZ}/nucleo)
target_link_libraries(servidor_gestor PRIVATE comun_sinc Qt6::Core Qt6::Sql Qt6::Network)
