cmake_minimum_required(VERSION 3.16)

project(mps_host_tests C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

enable_testing()

add_executable(test_mps_protocol
    test_mps_protocol.c
    ../../common/src/mps_protocol.c
)

target_include_directories(test_mps_protocol PRIVATE
    ../../common/include
)

target_compile_options(test_mps_protocol PRIVATE
    -Wall
    -Wextra
    -Werror
)

add_test(NAME test_mps_protocol COMMAND test_mps_protocol)

add_executable(test_mps_api
    test_mps_api.c
    mps_mock_data.c
    ../../common/src/mps_protocol.c
    ../../common/src/mps_api.c
    ../../common/src/mps_topic.c
    ../../common/src/mps_topic_catalog.c
)

target_include_directories(test_mps_api PRIVATE
    .
    ../../common/include
)

target_compile_options(test_mps_api PRIVATE
    -Wall
    -Wextra
    -Werror
)

add_test(NAME test_mps_api COMMAND test_mps_api)

add_executable(test_mps_topic_catalog
    test_mps_topic_catalog.c
    ../../common/src/mps_protocol.c
    ../../common/src/mps_api.c
    ../../common/src/mps_topic.c
    ../../common/src/mps_topic_catalog.c
)

target_include_directories(test_mps_topic_catalog PRIVATE
    ../../common/include
)

target_compile_options(test_mps_topic_catalog PRIVATE
    -Wall
    -Wextra
    -Werror
)

add_test(NAME test_mps_topic_catalog COMMAND test_mps_topic_catalog)

add_executable(test_mps_mock_data
    test_mps_mock_data.c
    mps_mock_data.c
    ../../common/src/mps_protocol.c
)

target_include_directories(test_mps_mock_data PRIVATE
    .
    ../../common/include
)

target_compile_options(test_mps_mock_data PRIVATE
    -Wall
    -Wextra
    -Werror
)

add_test(NAME test_mps_mock_data COMMAND test_mps_mock_data)

add_executable(test_mps_rx_policy
    test_mps_rx_policy.c
    mps_mock_data.c
    ../../common/src/mps_protocol.c
    ../../app/src/mps_rx_policy.c
    ../../common/src/mps_topic.c
    ../../common/src/mps_topic_catalog.c
)

target_include_directories(test_mps_rx_policy PRIVATE
    .
    ../../app/include
    ../../common/include
)

target_compile_options(test_mps_rx_policy PRIVATE
    -Wall
    -Wextra
    -Werror
)

add_test(NAME test_mps_rx_policy COMMAND test_mps_rx_policy)

add_executable(test_mps_error_log
    test_mps_error_log.c
    ../../app/src/mps_error_log.c
)

target_include_directories(test_mps_error_log PRIVATE
    ../../app/include
)

target_compile_definitions(test_mps_error_log PRIVATE TEST=1)

target_compile_options(test_mps_error_log PRIVATE
    -Wall
    -Wextra
    -Werror
)

add_test(NAME test_mps_error_log COMMAND test_mps_error_log)

add_executable(test_mps_retained
    test_mps_retained.c
    mps_mock_data.c
    ../../common/src/mps_protocol.c
    ../../app/src/mps_retained.c
    ../../common/src/mps_topic_catalog.c
)

target_include_directories(test_mps_retained PRIVATE
    .
    ../../app/include
    ../../common/include
)

target_compile_options(test_mps_retained PRIVATE
    -Wall
    -Wextra
    -Werror
)

add_test(NAME test_mps_retained COMMAND test_mps_retained)

add_executable(test_mps_middleware_flow
    test_mps_middleware_flow.c
    mps_mock_data.c
    ../../common/src/mps_protocol.c
    ../../app/src/mps_rx_policy.c
    ../../app/src/mps_retained.c
    ../../middleware/src/mem_pool.c
    ../../middleware/src/topic_tree.c
    ../../common/src/mps_topic.c
    ../../common/src/mps_topic_catalog.c
)

target_include_directories(test_mps_middleware_flow PRIVATE
    .
    ../../app/include
    ../../common/include
    ../../middleware/include
)

target_compile_definitions(test_mps_middleware_flow PRIVATE TEST=1)

target_compile_options(test_mps_middleware_flow PRIVATE
    -Wall
    -Wextra
    -Werror
)

add_test(NAME test_mps_middleware_flow COMMAND test_mps_middleware_flow)

add_executable(test_mps_tx_queue_flow
    test_mps_tx_queue_flow.c
    mps_mock_data.c
    ../../common/src/mps_protocol.c
    ../../common/src/mps_api.c
    ../../common/src/mps_topic.c
    ../../common/src/mps_topic_catalog.c
    ../../middleware/src/mem_pool.c
    ../../middleware/src/mps_tx_queue.c
)

target_include_directories(test_mps_tx_queue_flow PRIVATE
    .
    ../../common/include
    ../../middleware/include
)

target_compile_definitions(test_mps_tx_queue_flow PRIVATE
    TEST=1
    MPS_TX_QUEUE_CONTROL_DEPTH=1U
    MPS_TX_QUEUE_OTA_DEPTH=1U
    MPS_TX_QUEUE_STATE_DEPTH=1U
    MPS_TX_QUEUE_LOG_DEPTH=1U
)

target_compile_options(test_mps_tx_queue_flow PRIVATE
    -Wall
    -Wextra
    -Werror
)

add_test(NAME test_mps_tx_queue_flow COMMAND test_mps_tx_queue_flow)

add_executable(test_soc_mps_pubsub_qos
    test_soc_mps_pubsub_qos.c
    ../../common/src/mps_protocol.c
    ../../common/src/mps_api.c
    ../../common/src/mps_topic.c
    ../../common/src/mps_topic_catalog.c
    ../../middleware/src/mem_pool.c
    ../../middleware/src/mps_tx_queue.c
    ../../soc/src/soc_mps_pubsub.c
)

target_include_directories(test_soc_mps_pubsub_qos PRIVATE
    .
    ../../common/include
    ../../middleware/include
    ../../soc/include
)

target_compile_definitions(test_soc_mps_pubsub_qos PRIVATE
    TEST=1
    MPS_TX_QUEUE_CONTROL_DEPTH=1U
    MPS_TX_QUEUE_OTA_DEPTH=1U
    MPS_TX_QUEUE_STATE_DEPTH=1U
    MPS_TX_QUEUE_LOG_DEPTH=1U
)

target_compile_options(test_soc_mps_pubsub_qos PRIVATE
    -Wall
    -Wextra
    -Werror
)

add_test(NAME test_soc_mps_pubsub_qos COMMAND test_soc_mps_pubsub_qos)

add_executable(test_soc_mps_ota_transfer
    test_soc_mps_ota_transfer.c
    ../../common/src/mps_protocol.c
    ../../common/src/mps_api.c
    ../../common/src/mps_topic.c
    ../../common/src/mps_topic_catalog.c
    ../../middleware/src/mem_pool.c
    ../../middleware/src/mps_tx_queue.c
    ../../soc/src/soc_mps_pubsub.c
    ../../soc/src/soc_mps_ota.c
)

target_include_directories(test_soc_mps_ota_transfer PRIVATE
    .
    ../../common/include
    ../../middleware/include
    ../../soc/include
)

target_compile_definitions(test_soc_mps_ota_transfer PRIVATE
    TEST=1
    MPS_TX_QUEUE_CONTROL_DEPTH=1U
    MPS_TX_QUEUE_OTA_DEPTH=1U
    MPS_TX_QUEUE_STATE_DEPTH=1U
    MPS_TX_QUEUE_LOG_DEPTH=1U
)

target_compile_options(test_soc_mps_ota_transfer PRIVATE
    -Wall
    -Wextra
    -Werror
)

add_test(NAME test_soc_mps_ota_transfer COMMAND test_soc_mps_ota_transfer)

add_executable(test_mps_api_freertos_queue
    test_mps_api_freertos_queue.c
    mps_mock_data.c
    ../../app/src/mps_api_freertos.c
    ../../common/src/mps_protocol.c
    ../../common/src/mps_api.c
    ../../common/src/mps_topic.c
    ../../common/src/mps_topic_catalog.c
    ../../middleware/src/mem_pool.c
    ../../middleware/src/mps_tx_queue.c
)

target_include_directories(test_mps_api_freertos_queue PRIVATE
    .
    ../../app/include
    ../../common/include
    ../../middleware/include
)

target_compile_definitions(test_mps_api_freertos_queue PRIVATE
    TEST=1
    MPS_FREERTOS_USE_MIDDLEWARE_TX_QUEUE=1U
    MPS_TX_QUEUE_CONTROL_DEPTH=1U
    MPS_TX_QUEUE_OTA_DEPTH=1U
    MPS_TX_QUEUE_STATE_DEPTH=1U
    MPS_TX_QUEUE_LOG_DEPTH=1U
)

target_compile_options(test_mps_api_freertos_queue PRIVATE
    -Wall
    -Wextra
    -Werror
)

add_test(NAME test_mps_api_freertos_queue COMMAND test_mps_api_freertos_queue)

add_executable(test_mps_ota_receiver_4kb
    test_mps_ota_receiver_4kb.c
    ../../app/src/mps_ota_receiver.c
    ../../app/src/mps_ota_storage.c
    ../../common/src/mps_protocol.c
)

target_include_directories(test_mps_ota_receiver_4kb PRIVATE
    .
    ../../app/include
    ../../common/include
)

target_compile_definitions(test_mps_ota_receiver_4kb PRIVATE TEST=1)

target_compile_options(test_mps_ota_receiver_4kb PRIVATE
    -Wall
    -Wextra
    -Werror
)

add_test(NAME test_mps_ota_receiver_4kb COMMAND test_mps_ota_receiver_4kb)

add_executable(test_mps_ota_storage
    test_mps_ota_storage.c
    ../../app/src/mps_ota_receiver.c
    ../../app/src/mps_ota_storage.c
    ../../common/src/mps_protocol.c
)

target_include_directories(test_mps_ota_storage PRIVATE
    .
    ../../app/include
    ../../common/include
)

target_compile_definitions(test_mps_ota_storage PRIVATE TEST=1)

target_compile_options(test_mps_ota_storage PRIVATE
    -Wall
    -Wextra
    -Werror
)

add_test(NAME test_mps_ota_storage COMMAND test_mps_ota_storage)

add_executable(test_mps_ota_topic_adapter
    test_mps_ota_topic_adapter.c
    ../../app/src/mps_ota_receiver.c
    ../../app/src/mps_ota_storage.c
    ../../app/src/mps_ota_topic_adapter.c
    ../../common/src/mps_api.c
    ../../common/src/mps_protocol.c
    ../../common/src/mps_topic.c
    ../../common/src/mps_topic_catalog.c
)

target_include_directories(test_mps_ota_topic_adapter PRIVATE
    .
    ../../app/include
    ../../common/include
)

target_compile_definitions(test_mps_ota_topic_adapter PRIVATE TEST=1)

target_compile_options(test_mps_ota_topic_adapter PRIVATE
    -Wall
    -Wextra
    -Werror
)

add_test(NAME test_mps_ota_topic_adapter COMMAND test_mps_ota_topic_adapter)

add_executable(test_mps_ota_host_loopback
    test_mps_ota_host_loopback.c
    ../../app/src/mps_ota_receiver.c
    ../../app/src/mps_ota_storage.c
    ../../app/src/mps_ota_topic_adapter.c
    ../../soc/src/soc_mps_ota.c
    ../../soc/src/soc_mps_pubsub.c
    ../../common/src/mps_api.c
    ../../common/src/mps_protocol.c
    ../../common/src/mps_topic.c
    ../../common/src/mps_topic_catalog.c
    ../../middleware/src/mem_pool.c
    ../../middleware/src/mps_tx_queue.c
)

target_include_directories(test_mps_ota_host_loopback PRIVATE
    .
    ../../app/include
    ../../common/include
    ../../middleware/include
    ../../soc/include
)

target_compile_definitions(test_mps_ota_host_loopback PRIVATE
    TEST=1
    MPS_BLOCK_COUNT=24U
    MPS_TX_QUEUE_CONTROL_DEPTH=1U
    MPS_TX_QUEUE_OTA_DEPTH=1U
    MPS_TX_QUEUE_STATE_DEPTH=1U
    MPS_TX_QUEUE_LOG_DEPTH=1U
)

target_compile_options(test_mps_ota_host_loopback PRIVATE
    -Wall
    -Wextra
    -Werror
)

add_test(NAME test_mps_ota_host_loopback COMMAND test_mps_ota_host_loopback)

add_executable(test_soc_ota_send_app
    test_soc_ota_send_app.c
    ../../soc/tools/soc_ota_send_app.c
    ../../app/src/mps_ota_receiver.c
    ../../app/src/mps_ota_storage.c
    ../../app/src/mps_ota_topic_adapter.c
    ../../soc/src/soc_mps_ota.c
    ../../soc/src/soc_mps_pubsub.c
    ../../common/src/mps_api.c
    ../../common/src/mps_protocol.c
    ../../common/src/mps_topic.c
    ../../common/src/mps_topic_catalog.c
    ../../middleware/src/mem_pool.c
    ../../middleware/src/mps_tx_queue.c
)

target_include_directories(test_soc_ota_send_app PRIVATE
    .
    ../../app/include
    ../../common/include
    ../../middleware/include
    ../../soc/include
    ../../soc/tools
)

target_compile_definitions(test_soc_ota_send_app PRIVATE
    TEST=1
    SOC_OTA_SEND_APP_NO_MAIN=1
    MPS_BLOCK_COUNT=24U
    MPS_OTA_STORAGE_DEFAULT_SIZE=4096U
    MPS_TX_QUEUE_CONTROL_DEPTH=1U
    MPS_TX_QUEUE_OTA_DEPTH=1U
    MPS_TX_QUEUE_STATE_DEPTH=1U
    MPS_TX_QUEUE_LOG_DEPTH=1U
)

target_compile_options(test_soc_ota_send_app PRIVATE
    -Wall
    -Wextra
    -Werror
)

add_test(NAME test_soc_ota_send_app COMMAND test_soc_ota_send_app)

add_executable(soc_ota_send_app
    ../../soc/tools/soc_ota_send_app.c
    ../../soc/src/soc_mps_link_linux.c
    ../../soc/src/soc_mps_ota.c
    ../../soc/src/soc_mps_pubsub.c
    ../../common/src/mps_api.c
    ../../common/src/mps_protocol.c
    ../../common/src/mps_topic.c
    ../../common/src/mps_topic_catalog.c
    ../../middleware/src/mem_pool.c
    ../../middleware/src/mps_tx_queue.c
    ../../app/src/mps_ota_receiver.c
    ../../app/src/mps_ota_storage.c
    ../../app/src/mps_ota_topic_adapter.c
)

target_include_directories(soc_ota_send_app PRIVATE
    ../../app/include
    ../../common/include
    ../../middleware/include
    ../../soc/include
    ../../soc/tools
)

target_compile_definitions(soc_ota_send_app PRIVATE
    TEST=1
    SOC_OTA_SEND_APP_ENABLE_SPI_GPIO=1
    MPS_BLOCK_COUNT=24U
    MPS_OTA_STORAGE_DEFAULT_SIZE=393216U
)

target_compile_options(soc_ota_send_app PRIVATE
    -Wall
    -Wextra
    -Werror
)

add_executable(test_mps_ota_boot_flag_commit
    test_mps_ota_boot_flag_commit.c
    ../../app/src/mps_ota_receiver.c
    ../../app/src/mps_ota_storage.c
    ../../app/src/mps_boot_flag_storage.c
    ../../common/src/mps_protocol.c
    ../../boot_shared/src/mps_boot_flag.c
)

target_include_directories(test_mps_ota_boot_flag_commit PRIVATE
    .
    ../../app/include
    ../../common/include
    ../../boot_shared/include
)

target_compile_definitions(test_mps_ota_boot_flag_commit PRIVATE
    TEST=1
    MPS_OTA_ENABLE_BOOT_FLAG_COMMIT=1U
    MPS_OTA_TARGET_APP_BASE_ADDR=0x08080000UL
    MPS_OTA_TARGET_APP_MAX_ADDR=0x080E0000UL
)

target_compile_options(test_mps_ota_boot_flag_commit PRIVATE
    -Wall
    -Wextra
    -Werror
)

add_test(NAME test_mps_ota_boot_flag_commit
    COMMAND test_mps_ota_boot_flag_commit)

add_executable(test_mps_mem_pool
    test_mps_mem_pool.c
    ../../middleware/src/mem_pool.c
)

target_include_directories(test_mps_mem_pool PRIVATE
    ../../middleware/include
)

target_compile_definitions(test_mps_mem_pool PRIVATE TEST=1)

target_compile_options(test_mps_mem_pool PRIVATE
    -Wall
    -Wextra
    -Werror
)

add_test(NAME test_mps_mem_pool COMMAND test_mps_mem_pool)

add_executable(test_mps_boot_flag
    test_mps_boot_flag.c
    ../../boot_shared/src/mps_boot_flag.c
)

target_include_directories(test_mps_boot_flag PRIVATE
    ../../boot_shared/include
)

target_compile_options(test_mps_boot_flag PRIVATE
    -Wall
    -Wextra
    -Werror
)

add_test(NAME test_mps_boot_flag COMMAND test_mps_boot_flag)

add_executable(mps_boot_flag_make
    ../../tools/mps_boot_flag_make.c
    ../../boot_shared/src/mps_boot_flag.c
)

target_include_directories(mps_boot_flag_make PRIVATE
    ../../boot_shared/include
)

target_compile_options(mps_boot_flag_make PRIVATE
    -Wall
    -Wextra
    -Werror
)
