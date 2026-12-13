anpcx_add_module(application Planner.cpp BuildService.cpp SyncService.cpp InspectService.cpp SupportService.cpp ToolchainService.cpp
    BenchmarkService.cpp Optimizer.cpp Distribution.cpp
    ManagedTools.cpp SelfService.cpp)
target_link_libraries(anpcx_application
    PUBLIC anpcx::build
    PRIVATE anpcx::artifact nlohmann_json::nlohmann_json)
