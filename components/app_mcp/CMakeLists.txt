idf_component_register(
    SRCS "app_mcp.c"
    INCLUDE_DIRS "include"
    PRIV_REQUIRES
        mcp-c-sdk
)
