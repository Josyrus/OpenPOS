cmake_minimum_required(VERSION 3.16)
file(STRINGS "${CMAKE_SOURCE_DIR}/VERSION" OPENPOS_VERSION LIMIT_COUNT 1) # la misma que usa el instalador
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${CMAKE_SOURCE_DIR}/VERSION")
project(OpenPOS VERSION ${OPENPOS_VERSION} LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)
set(CMAKE_AUTOUIC ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON) # build/compile_commands.json para clangd (ver .clangd)

find_package(Qt6 REQUIRED COMPONENTS Widgets Sql Network PrintSupport SerialPort) # SerialPort: báscula
find_package(OpenSSL REQUIRED COMPONENTS Crypto) # crea el certificado propio del escáner (HTTPS)
find_package(ZLIB REQUIRED) # ZIP que exporta Soft Restaurant, y pedidos en .ods y .xlsx
find_package(Qt6Keychain REQUIRED) # contraseña de la base central en el llavero del sistema
find_package(ZXing REQUIRED) # lee el QR de CoDi de la captura del banco para dibujarlo limpio

qt_standard_project_setup()

file(GLOB_RECURSE SOURCES
    src/*.cpp
    src/*.h
)

qt_add_executable(OpenPOS
    ${SOURCES}
    resources/resources.qrc
)

target_include_directories(OpenPOS PRIVATE
    src
    src/database
    src/models
    src/services
    src/ui
)

target_link_libraries(OpenPOS PRIVATE
    Qt6::Widgets
    Qt6::Sql
    Qt6::Network
    Qt6::PrintSupport
    Qt6::SerialPort
    OpenSSL::Crypto
    Qt6Keychain::Qt6Keychain
    ZXing::ZXing
    ZLIB::ZLIB
)
if(WIN32)
    target_link_libraries(OpenPOS PRIVATE winspool) # abre el cajón de dinero
endif()

# Ícono del programa. Windows: dentro del .exe. Va en un objeto aparte y con ruta relativa a build/: windres falla con
# las comillas de las definiciones de OpenPOS y con espacios en la ruta (C:/Users/Juan Pérez).
if(WIN32)
    configure_file(packaging/windows/OpenPOS.ico OpenPOS.ico COPYONLY)
    configure_file(packaging/windows/OpenPOS.rc OpenPOS.rc COPYONLY)
    set_source_files_properties("${CMAKE_BINARY_DIR}/OpenPOS.rc" PROPERTIES OBJECT_DEPENDS "${CMAKE_BINARY_DIR}/OpenPOS.ico")
    add_library(OpenPOSIcon OBJECT "${CMAKE_BINARY_DIR}/OpenPOS.rc")
    set_target_properties(OpenPOSIcon PROPERTIES AUTOMOC OFF AUTORCC OFF AUTOUIC OFF)
    target_sources(OpenPOS PRIVATE $<TARGET_OBJECTS:OpenPOSIcon>)
elseif(UNIX AND NOT APPLE)
    # Linux: cmake --install build --prefix ~/.local lo agrega al menú (en Wayland el ícono de la ventana sale de ahí).
    # Abre el de build/, no una copia: así recompilar basta. El botón Actualizar lo cambia por el AppImage.
    file(READ packaging/linux/OpenPOS.desktop desktop)
    string(REPLACE "Exec=OpenPOS" "Exec=\"${CMAKE_BINARY_DIR}/OpenPOS\"" desktop "${desktop}")
    file(WRITE "${CMAKE_BINARY_DIR}/OpenPOS.desktop" "${desktop}")
    install(FILES "${CMAKE_BINARY_DIR}/OpenPOS.desktop" DESTINATION share/applications)
    install(FILES icon.svg DESTINATION share/icons/hicolor/scalable/apps RENAME OpenPOS.svg)
endif()

# Traducciones (Configuración → Idioma): en el código van claves (common_cancel) y cada idioma, también
# el español, tiene su .ts. Obligatorio: sin él se verían las claves. Tras cambiar textos: cmake --build build --target update_translations
find_package(Qt6 REQUIRED COMPONENTS LinguistTools)
qt_add_translations(OpenPOS
    TS_FILES translations/openpos_es.ts translations/openpos_en.ts translations/openpos_pt.ts translations/openpos_fr.ts translations/openpos_zh_CN.ts
    RESOURCE_PREFIX /i18n)

target_compile_definitions(OpenPOS PRIVATE OPENPOS_VERSION="${OPENPOS_VERSION}")

# Los datos (pos.db) viven en ~/.local/share/OpenPOS (Linux) o %LOCALAPPDATA%/OpenPOS (Windows), no junto al ejecutable
set_target_properties(OpenPOS PROPERTIES
    WIN32_EXECUTABLE TRUE # si no, Windows abre una consola junto a la app
)
if(UNIX)
    set_target_properties(OpenPOS PROPERTIES ENABLE_EXPORTS TRUE) # el registro de errores dice en qué función falló
endif()

# Pruebas (opcional): cmake --build build && ctest --test-dir build
find_package(Qt6 QUIET COMPONENTS Test)
if(Qt6Test_FOUND)
    enable_testing()
    qt_add_executable(ScannerServerTest tests/ScannerServerTest.cpp
        src/services/ScannerServer.cpp src/services/include/ScannerServer.h src/services/TlsIdentity.cpp)
    target_link_libraries(ScannerServerTest PRIVATE Qt6::Network Qt6::Test OpenSSL::Crypto)
    add_test(NAME ScannerServerTest COMMAND ScannerServerTest)
    qt_add_executable(UpdaterTest tests/UpdaterTest.cpp src/services/Updater.cpp src/services/include/Updater.h src/services/Launcher.cpp)
    target_link_libraries(UpdaterTest PRIVATE Qt6::Network Qt6::Test)
    add_test(NAME UpdaterTest COMMAND UpdaterTest)
    qt_add_executable(ErrorLogTest tests/ErrorLogTest.cpp src/services/ErrorLog.cpp)
    target_link_libraries(ErrorLogTest PRIVATE Qt6::Core Qt6::Test)
    add_test(NAME ErrorLogTest COMMAND ErrorLogTest)
    qt_add_executable(PermissionsTest tests/PermissionsTest.cpp)
    target_link_libraries(PermissionsTest PRIVATE Qt6::Test)
    add_test(NAME PermissionsTest COMMAND PermissionsTest)
    qt_add_executable(ThemeFileTest tests/ThemeFileTest.cpp src/services/ThemeFile.cpp)
    target_compile_definitions(ThemeFileTest PRIVATE OPENPOS_SOURCE_DIR="${CMAKE_SOURCE_DIR}")
    target_link_libraries(ThemeFileTest PRIVATE Qt6::Gui Qt6::Test)
    add_test(NAME ThemeFileTest COMMAND ThemeFileTest)
    qt_add_executable(ProductCsvTest tests/ProductCsvTest.cpp
        src/services/ProductCsv.cpp src/services/include/ProductCsv.h)
    target_link_libraries(ProductCsvTest PRIVATE Qt6::Core Qt6::Test)
    add_test(NAME ProductCsvTest COMMAND ProductCsvTest)
    qt_add_executable(SoftRestaurantTest tests/SoftRestaurantTest.cpp src/services/SoftRestaurant.cpp src/services/ProductCsv.cpp)
    target_link_libraries(SoftRestaurantTest PRIVATE Qt6::Core Qt6::Test ZLIB::ZLIB)
    add_test(NAME SoftRestaurantTest COMMAND SoftRestaurantTest)
    qt_add_executable(OrderFileTest tests/OrderFileTest.cpp src/services/OrderFile.cpp src/services/ProductCsv.cpp)
    target_link_libraries(OrderFileTest PRIVATE Qt6::Gui Qt6::Test ZLIB::ZLIB)
    add_test(NAME OrderFileTest COMMAND OrderFileTest)
    set_tests_properties(OrderFileTest PROPERTIES ENVIRONMENT QT_QPA_PLATFORM=offscreen)
    qt_add_executable(PointPaymentTest tests/PointPaymentTest.cpp src/services/PointPayment.cpp src/services/include/PointPayment.h)
    target_link_libraries(PointPaymentTest PRIVATE Qt6::Network Qt6::Test)
    add_test(NAME PointPaymentTest COMMAND PointPaymentTest)
    qt_add_executable(ScaleTest tests/ScaleTest.cpp src/services/Scale.cpp src/services/include/Scale.h)
    target_link_libraries(ScaleTest PRIVATE Qt6::SerialPort Qt6::Test)
    add_test(NAME ScaleTest COMMAND ScaleTest)
    qt_add_executable(CustomerDisplayTest tests/CustomerDisplayTest.cpp src/ui/CustomerDisplay.cpp src/ui/Theme.cpp src/ui/Motion.cpp src/services/ThemeFile.cpp
        src/services/BarcodeGenerator.cpp src/third_party/qrcodegen/qrcodegen.cpp)
    target_link_libraries(CustomerDisplayTest PRIVATE Qt6::Widgets Qt6::Test ZXing::ZXing)
    add_test(NAME CustomerDisplayTest COMMAND CustomerDisplayTest)
    set_tests_properties(CustomerDisplayTest PROPERTIES ENVIRONMENT QT_QPA_PLATFORM=offscreen)
    qt_add_executable(BarcodeTest tests/BarcodeTest.cpp src/services/BarcodeGenerator.cpp src/third_party/qrcodegen/qrcodegen.cpp)
    target_link_libraries(BarcodeTest PRIVATE Qt6::Gui Qt6::Test ZXing::ZXing)
    add_test(NAME BarcodeTest COMMAND BarcodeTest)
    set_tests_properties(BarcodeTest PROPERTIES ENVIRONMENT QT_QPA_PLATFORM=offscreen) # dibuja texto: sin pantalla
    qt_add_executable(TicketPrinterTest tests/TicketPrinterTest.cpp src/services/TicketPrinter.cpp src/ui/PrintDialog.cpp
        src/services/LabelPrinter.cpp src/ui/LabelDialog.cpp
        src/services/BarcodeGenerator.cpp src/third_party/qrcodegen/qrcodegen.cpp)
    target_include_directories(TicketPrinterTest PRIVATE src/services)
    target_link_libraries(TicketPrinterTest PRIVATE Qt6::PrintSupport Qt6::Test ZXing::ZXing $<$<BOOL:${WIN32}>:winspool>)
    add_test(NAME TicketPrinterTest COMMAND TicketPrinterTest)
    set_tests_properties(TicketPrinterTest PROPERTIES ENVIRONMENT QT_QPA_PLATFORM=offscreen)
    # Con OPENPOS_TEST_PG="host:puerto:base:usuario" corre contra PostgreSQL en vez de SQLite.
    file(GLOB DATABASE_SOURCES src/database/*.cpp)
    qt_add_executable(DatabaseTest tests/DatabaseTest.cpp ${DATABASE_SOURCES})
    target_include_directories(DatabaseTest PRIVATE src/database)
    target_link_libraries(DatabaseTest PRIVATE Qt6::Sql Qt6::Gui Qt6::Network Qt6::Test OpenSSL::Crypto Qt6Keychain::Qt6Keychain)
    add_test(NAME DatabaseTest COMMAND DatabaseTest)
    qt_add_executable(MigrationTest tests/MigrationTest.cpp ${DATABASE_SOURCES} src/services/TlsIdentity.cpp) # se salta sin OPENPOS_TEST_PG
    target_include_directories(MigrationTest PRIVATE src/database)
    target_link_libraries(MigrationTest PRIVATE Qt6::Sql Qt6::Gui Qt6::Network Qt6::Test OpenSSL::Crypto Qt6Keychain::Qt6Keychain)
    add_test(NAME MigrationTest COMMAND MigrationTest)
    qt_add_executable(PhoneApiTest tests/PhoneApiTest.cpp ${DATABASE_SOURCES}
        src/services/PhoneApi.cpp src/services/CustomerApi.cpp src/services/ScannerServer.cpp src/services/SessionManager.cpp src/services/TelegramService.cpp
        src/services/include/ScannerServer.h src/services/include/TelegramService.h src/services/TlsIdentity.cpp)
    target_include_directories(PhoneApiTest PRIVATE src/database src/services)
    target_link_libraries(PhoneApiTest PRIVATE Qt6::Sql Qt6::Gui Qt6::Network Qt6::Test OpenSSL::Crypto Qt6Keychain::Qt6Keychain)
    add_test(NAME PhoneApiTest COMMAND PhoneApiTest)
    qt_add_executable(ServerEncryptionTest tests/ServerEncryptionTest.cpp # lo real solo con OPENPOS_TEST_PG_SETUP
        src/services/ServerEncryption.cpp src/services/TlsIdentity.cpp)
    target_link_libraries(ServerEncryptionTest PRIVATE Qt6::Sql Qt6::Network Qt6::Test OpenSSL::Crypto)
    add_test(NAME ServerEncryptionTest COMMAND ServerEncryptionTest)
    foreach(test ProductCsvTest SoftRestaurantTest CustomerDisplayTest PointPaymentTest TicketPrinterTest DatabaseTest MigrationTest PhoneApiTest) # leen openpos_es.ts (SpanishTexts.h)
        target_compile_definitions(${test} PRIVATE OPENPOS_SOURCE_DIR="${CMAKE_SOURCE_DIR}")
    endforeach()
endif()
# Textos del programa y del menú web de clientes: solo si hay Node.js.
find_program(NODE_EXECUTABLE node)
if(NODE_EXECUTABLE)
    enable_testing()
    add_test(NAME TranslationsTest COMMAND ${NODE_EXECUTABLE} ${CMAKE_SOURCE_DIR}/tests/translations_test.js ${CMAKE_SOURCE_DIR})
    add_test(NAME WebI18nTest COMMAND ${NODE_EXECUTABLE} ${CMAKE_SOURCE_DIR}/tests/web_i18n_test.js ${CMAKE_SOURCE_DIR})
endif()
