//go:build windows && amd64

#include <windows.h>
#include "autolang_cabi.h"

/* Function pointer table loaded at runtime from embedded autolang_cabi.dll */
typedef AutolangCompiler *(*pfn_al_compiler_create)(const char *);
typedef void (*pfn_al_compiler_destroy)(AutolangCompiler *);
typedef void (*pfn_al_compiler_set_host_object_destructor)(AutolangCompiler *, AlHandleReleaseCallback);
typedef void (*pfn_al_string_free)(char *);

typedef int (*pfn_al_compiler_compile)(AutolangCompiler *, const char *, const char *);
typedef int (*pfn_al_compiler_run)(AutolangCompiler *);
typedef int (*pfn_al_compiler_compile_and_run)(AutolangCompiler *, const char *, const char *);
typedef void (*pfn_al_compiler_refresh)(AutolangCompiler *);
typedef void (*pfn_al_compiler_load_builtin_libraries)(AutolangCompiler *);

typedef char *(*pfn_al_compiler_get_output)(AutolangCompiler *);
typedef void (*pfn_al_compiler_set_output)(AutolangCompiler *, const char *);
typedef void (*pfn_al_compiler_clear_output)(AutolangCompiler *);

typedef int (*pfn_al_compiler_has_error)(AutolangCompiler *);
typedef int (*pfn_al_compiler_has_exception)(AutolangCompiler *);
typedef char *(*pfn_al_compiler_get_exception_message)(AutolangCompiler *);
typedef char *(*pfn_al_compiler_get_exception_json)(AutolangCompiler *);
typedef void (*pfn_al_compiler_throw_exception)(AutolangCompiler *, const char *);
typedef void (*pfn_al_compiler_set_on_error)(AutolangCompiler *, uintptr_t, AlLogCallback, AlHandleReleaseCallback);
typedef void (*pfn_al_compiler_set_on_warning)(AutolangCompiler *, uintptr_t, AlLogCallback, AlHandleReleaseCallback);

typedef void (*pfn_al_compiler_set_strict_mode)(AutolangCompiler *, int);
typedef int (*pfn_al_compiler_get_strict_mode)(AutolangCompiler *);
typedef void (*pfn_al_compiler_set_kotlin_compat)(AutolangCompiler *, int);
typedef void (*pfn_al_compiler_set_show_warnings)(AutolangCompiler *, int);
typedef int (*pfn_al_compiler_get_show_warnings)(AutolangCompiler *);
typedef void (*pfn_al_compiler_set_allow_implicit_var_declaration)(AutolangCompiler *, int);
typedef int (*pfn_al_compiler_get_allow_implicit_var_declaration)(AutolangCompiler *);
typedef void (*pfn_al_compiler_set_main_source_config)(AutolangCompiler *, int, int);

typedef void (*pfn_al_compiler_set_limit_opcode_count)(AutolangCompiler *, uint32_t);
typedef uint32_t (*pfn_al_compiler_get_limit_opcode_count)(AutolangCompiler *);
typedef void (*pfn_al_compiler_set_max_managed_memory)(AutolangCompiler *, size_t);
typedef size_t (*pfn_al_compiler_get_max_managed_memory)(AutolangCompiler *);
typedef size_t (*pfn_al_compiler_get_current_managed_memory)(AutolangCompiler *);
typedef void (*pfn_al_compiler_set_enable_gc)(AutolangCompiler *, int);
typedef int (*pfn_al_compiler_get_enable_gc)(AutolangCompiler *);
typedef size_t (*pfn_al_compiler_collect_garbage)(AutolangCompiler *);
typedef void (*pfn_al_compiler_set_keep_alive_after_run)(AutolangCompiler *, int);
typedef int (*pfn_al_compiler_get_keep_alive_after_run)(AutolangCompiler *);
typedef int (*pfn_al_compiler_is_program_alive)(AutolangCompiler *);
typedef char *(*pfn_al_compiler_release_program)(AutolangCompiler *);
typedef AlCallStatus (*pfn_al_compiler_call_function)(AutolangCompiler *, const char *, uint32_t, uintptr_t, AlHostArgumentCallback, AlHostReturnCallback, char **, char **);
typedef AlCallStatus (*pfn_al_compiler_call_function_by_id)(AutolangCompiler *, uint32_t, uint32_t, uintptr_t, AlHostArgumentCallback, AlHostReturnCallback, char **, char **);
typedef AlCallStatus (*pfn_al_compiler_call_held_function)(AutolangCompiler *, uint64_t, uint32_t, uintptr_t, AlHostArgumentCallback, AlHostReturnCallback, char **, char **);
typedef uint64_t (*pfn_al_notifier_hold_function)(AutolangNotifier *, AutolangObject *);
typedef void (*pfn_al_compiler_drop_function)(AutolangCompiler *, uint64_t);
typedef int (*pfn_al_compiler_is_function_held)(AutolangCompiler *, uint64_t);
typedef int (*pfn_al_compiler_get_held_function_param_count)(AutolangCompiler *, uint64_t);
typedef AutolangCompiler *(*pfn_al_notifier_get_compiler)(AutolangNotifier *);
typedef void (*pfn_al_compiler_set_execution_timeout_ms)(AutolangCompiler *, uint32_t);
typedef uint32_t (*pfn_al_compiler_get_execution_timeout_ms)(AutolangCompiler *);

typedef void (*pfn_al_compiler_clear_domain_rules)(AutolangCompiler *);
typedef void (*pfn_al_compiler_add_domain_rule)(AutolangCompiler *, int, const char *);
typedef void (*pfn_al_compiler_apply_domain_rules)(AutolangCompiler *);
typedef void (*pfn_al_compiler_set_allow_file_read)(AutolangCompiler *, int);
typedef void (*pfn_al_compiler_set_allow_file_write)(AutolangCompiler *, int);
typedef void (*pfn_al_compiler_set_allow_file_delete)(AutolangCompiler *, int);
typedef void (*pfn_al_compiler_clear_path_rules)(AutolangCompiler *);
typedef void (*pfn_al_compiler_add_path_rule)(AutolangCompiler *, int, const char *);
typedef void (*pfn_al_compiler_apply_path_rules)(AutolangCompiler *);
typedef void (*pfn_al_compiler_set_file_base_path)(AutolangCompiler *, const char *);

typedef int (*pfn_al_compiler_register_builtin_library)(
    AutolangCompiler *, const char *, const char *, int, int, int,
    const AlNativeFuncEntry *, size_t, AlNativeInvokeCallback, AlHandleReleaseCallback);

typedef AlValueKind (*pfn_al_obj_get_kind)(AutolangNotifier *, AutolangObject *);
typedef uint32_t (*pfn_al_obj_get_class_id)(AutolangObject *);
typedef char *(*pfn_al_obj_get_class_name)(AutolangNotifier *, AutolangObject *);
typedef int64_t (*pfn_al_obj_as_int)(AutolangObject *);
typedef double (*pfn_al_obj_as_float)(AutolangObject *);
typedef int (*pfn_al_obj_as_bool)(AutolangObject *);
typedef uint32_t (*pfn_al_obj_as_char)(AutolangObject *);
typedef const char *(*pfn_al_obj_as_string)(AutolangObject *, size_t *);
typedef const uint8_t *(*pfn_al_obj_as_bytes)(AutolangObject *, size_t *);
typedef char *(*pfn_al_obj_as_json_string)(AutolangObject *, size_t *);
typedef uintptr_t (*pfn_al_obj_as_host_handle)(AutolangObject *);

typedef size_t (*pfn_al_obj_array_len)(AutolangObject *);
typedef AlValueKind (*pfn_al_obj_array_storage_kind)(AutolangObject *);
typedef int64_t (*pfn_al_obj_array_get_int)(AutolangObject *, size_t);
typedef double (*pfn_al_obj_array_get_float)(AutolangObject *, size_t);
typedef AutolangObject *(*pfn_al_obj_array_get_obj)(AutolangObject *, size_t);

typedef int (*pfn_al_obj_set_copy_items)(AutolangNotifier *, AutolangObject *, AutolangObject ***, size_t *, int *);
typedef int (*pfn_al_obj_map_copy_entries)(AutolangNotifier *, AutolangObject *, AutolangObject ***, AutolangObject ***, size_t *, int *);
typedef void (*pfn_al_obj_free_temp_list)(AutolangNotifier *, AutolangObject **, size_t, int);

typedef size_t (*pfn_al_obj_member_count)(AutolangNotifier *, AutolangObject *);
typedef int (*pfn_al_obj_member_get_at)(AutolangNotifier *, AutolangObject *, size_t, const char **, size_t *, AutolangObject **);

typedef AutolangObject *(*pfn_al_notifier_create_null)(AutolangNotifier *);
typedef AutolangObject *(*pfn_al_notifier_create_int)(AutolangNotifier *, int64_t);
typedef AutolangObject *(*pfn_al_notifier_create_float)(AutolangNotifier *, double);
typedef AutolangObject *(*pfn_al_notifier_create_bool)(AutolangNotifier *, int);
typedef AutolangObject *(*pfn_al_notifier_create_char)(AutolangNotifier *, uint32_t);
typedef AutolangObject *(*pfn_al_notifier_create_string)(AutolangNotifier *, const char *, size_t);
typedef AutolangObject *(*pfn_al_notifier_create_bytes)(AutolangNotifier *, const uint8_t *, size_t);
typedef AutolangObject *(*pfn_al_notifier_create_json_from_string)(AutolangNotifier *, const char *, size_t);
typedef AutolangObject *(*pfn_al_notifier_create_host_object)(AutolangNotifier *, uint32_t, uintptr_t);

typedef AutolangObject *(*pfn_al_notifier_create_array)(AutolangNotifier *, uint32_t, uint32_t, int);
typedef void (*pfn_al_notifier_array_add)(AutolangNotifier *, AutolangObject *, AutolangObject *);

typedef AutolangObject *(*pfn_al_notifier_create_set)(AutolangNotifier *, uint32_t, uint32_t, int);
typedef void (*pfn_al_notifier_set_add)(AutolangNotifier *, AutolangObject *, AutolangObject *, uint32_t, int);

typedef AutolangObject *(*pfn_al_notifier_create_map)(AutolangNotifier *, uint32_t, uint32_t, int);
typedef void (*pfn_al_notifier_map_put)(AutolangNotifier *, AutolangObject *, AutolangObject *, AutolangObject *, uint32_t, int);

typedef AutolangObject *(*pfn_al_notifier_create_class_object)(AutolangNotifier *, uint32_t);
typedef void (*pfn_al_notifier_class_object_set_member)(AutolangObject *, size_t, AutolangObject *);

typedef void (*pfn_al_notifier_release)(AutolangNotifier *, AutolangObject *);
typedef void (*pfn_al_notifier_throw_exception)(AutolangNotifier *, const char *);
typedef int (*pfn_al_notifier_has_exception)(AutolangNotifier *);

typedef AlValueKind (*pfn_al_notifier_get_class_kind)(AutolangNotifier *, uint32_t);
typedef char *(*pfn_al_notifier_get_class_name)(AutolangNotifier *, uint32_t);
typedef int (*pfn_al_notifier_get_generic_info)(AutolangNotifier *, uint32_t, uint32_t *, int *, uint32_t *, int *);
typedef size_t (*pfn_al_notifier_get_class_member_count)(AutolangNotifier *, uint32_t);
typedef int (*pfn_al_notifier_get_class_member_info)(AutolangNotifier *, uint32_t, size_t, const char **, size_t *, size_t *, uint32_t *, int *);

typedef int (*pfn_al_compiler_is_available_type)(AutolangCompiler *, const char *);
typedef int (*pfn_al_compiler_is_available_function)(AutolangCompiler *, const char *);
typedef int (*pfn_al_compiler_is_available_class)(AutolangCompiler *, const char *);
typedef int (*pfn_al_compiler_is_available_global_variable)(AutolangCompiler *, const char *);

typedef char *(*pfn_al_compiler_get_libraries_json)(AutolangCompiler *);
typedef char *(*pfn_al_compiler_get_classes_json)(AutolangCompiler *);
typedef char *(*pfn_al_compiler_get_functions_json)(AutolangCompiler *);
typedef char *(*pfn_al_compiler_get_diagnostics_json)(AutolangCompiler *);
typedef void (*pfn_al_compiler_clear_diagnostics)(AutolangCompiler *);
typedef char *(*pfn_al_compiler_check_script_json)(AutolangCompiler *, const char *);
typedef char *(*pfn_al_compiler_check_script_with_path_json)(AutolangCompiler *, const char *, const char *);
typedef char *(*pfn_al_compiler_get_script_symbols_json)(AutolangCompiler *, const char *);
typedef char *(*pfn_al_compiler_get_script_symbols_with_path_json)(AutolangCompiler *, const char *, const char *);
typedef char *(*pfn_al_compiler_type_of_json)(AutolangCompiler *, const char *, uint32_t, uint32_t);
typedef char *(*pfn_al_compiler_scope_at_json)(AutolangCompiler *, const char *, uint32_t, uint32_t);

typedef char *(*pfn_al_compiler_analyze_json)(AutolangCompiler *, const char *, const char *);
typedef char *(*pfn_al_compiler_analyze_project_json)(AutolangCompiler *, const char *, const char *);
typedef void (*pfn_al_compiler_dispose_analysis)(AutolangCompiler *);
typedef char *(*pfn_al_compiler_get_type_at_position_json)(AutolangCompiler *, const char *, uint32_t, uint32_t);
typedef char *(*pfn_al_compiler_get_definition_at_position_json)(AutolangCompiler *, const char *, uint32_t, uint32_t);
typedef char *(*pfn_al_compiler_find_references_json)(AutolangCompiler *, const char *, uint32_t, uint32_t, int);
typedef char *(*pfn_al_compiler_prepare_rename_json)(AutolangCompiler *, const char *, uint32_t, uint32_t);
typedef char *(*pfn_al_compiler_get_rename_edits_json)(AutolangCompiler *, const char *, uint32_t, uint32_t, const char *);
typedef char *(*pfn_al_compiler_get_completions_json)(AutolangCompiler *, const char *, uint32_t, uint32_t);
typedef char *(*pfn_al_compiler_get_signature_help_json)(AutolangCompiler *, const char *, uint32_t, uint32_t);

typedef char *(*pfn_al_compiler_get_execution_report_json)(AutolangCompiler *);
typedef void (*pfn_al_compiler_set_collect_detailed_metrics)(AutolangCompiler *, int);
typedef int (*pfn_al_compiler_get_collect_detailed_metrics)(AutolangCompiler *);
typedef void (*pfn_al_compiler_set_max_native_calls)(AutolangCompiler *, uint64_t);
typedef void (*pfn_al_compiler_clear_max_native_calls)(AutolangCompiler *);
typedef int (*pfn_al_compiler_has_max_native_calls)(AutolangCompiler *, uint64_t *);
typedef void (*pfn_al_compiler_set_native_function_limit)(AutolangCompiler *, const char *, uint64_t);
typedef void (*pfn_al_compiler_clear_native_call_limits)(AutolangCompiler *);
typedef char *(*pfn_al_compiler_set_native_call_limits_json)(AutolangCompiler *, const char *);
typedef void (*pfn_al_compiler_request_cancel)(AutolangCompiler *);
typedef void (*pfn_al_compiler_reset_cancel)(AutolangCompiler *);
typedef int (*pfn_al_compiler_is_cancelled)(AutolangCompiler *);
typedef char *(*pfn_al_compiler_export_api_schema_json)(AutolangCompiler *, const char *);
typedef char *(*pfn_al_compiler_export_api_markdown)(AutolangCompiler *, const char *);
typedef char *(*pfn_al_compiler_export_compact_schema)(AutolangCompiler *, const char *);
typedef char *(*pfn_al_compiler_get_structured_diagnostics_json)(AutolangCompiler *);
typedef AutolangCancelToken *(*pfn_al_cancel_token_create)(void);
typedef void (*pfn_al_cancel_token_destroy)(AutolangCancelToken *);
typedef void (*pfn_al_cancel_token_cancel)(AutolangCancelToken *);
typedef void (*pfn_al_cancel_token_reset)(AutolangCancelToken *);
typedef int (*pfn_al_cancel_token_is_cancelled)(AutolangCancelToken *);
typedef int (*pfn_al_compiler_run_with_token)(AutolangCompiler *, AutolangCancelToken *);
typedef int (*pfn_al_compiler_compile_and_run_with_token)(AutolangCompiler *, const char *, const char *, AutolangCancelToken *);
typedef void (*pfn_al_compiler_set_trace_config_json)(AutolangCompiler *, const char *);
typedef char *(*pfn_al_compiler_get_execution_trace_json)(AutolangCompiler *);
typedef void (*pfn_al_compiler_clear_execution_trace)(AutolangCompiler *);
typedef char *(*pfn_al_compiler_register_native_metadata_json)(AutolangCompiler *, const char *);
typedef void (*pfn_al_compiler_clear_native_metadata)(AutolangCompiler *);
typedef char *(*pfn_al_compiler_set_capability_policy_json)(AutolangCompiler *, const char *);
typedef void (*pfn_al_compiler_allow_capability)(AutolangCompiler *, const char *);
typedef void (*pfn_al_compiler_clear_capability_policy)(AutolangCompiler *);
typedef char *(*pfn_al_compiler_get_dependencies_json)(AutolangCompiler *, uint64_t);
typedef char *(*pfn_al_compiler_analyze_dependencies_json)(AutolangCompiler *, const char *, const char *);
typedef char *(*pfn_al_compiler_get_required_capabilities_json)(AutolangCompiler *, uint64_t);
typedef char *(*pfn_al_compiler_get_side_effects_json)(AutolangCompiler *, uint64_t);
typedef void (*pfn_al_compiler_dispose_analysis_by_id)(AutolangCompiler *, uint64_t);
typedef char *(*pfn_al_compiler_set_native_mock_json)(AutolangCompiler *, const char *, const char *);
typedef void (*pfn_al_compiler_clear_native_mocks)(AutolangCompiler *);
typedef char *(*pfn_al_compiler_dry_run_json)(AutolangCompiler *, const char *, const char *, const char *);
typedef char *(*pfn_al_format_source)(const char *, const char *);
typedef char *(*pfn_al_format_range)(const char *, uint32_t, uint32_t, const char *);
typedef char *(*pfn_al_compiler_lint_json)(AutolangCompiler *, const char *, const char *);
typedef char *(*pfn_al_compiler_get_code_actions_json)(AutolangCompiler *, const char *, const char *, uint32_t, uint32_t);
typedef AutolangProgram *(*pfn_al_compiler_compile_program)(AutolangCompiler *, const char *, const char *, const char *, char **);
typedef void (*pfn_al_program_destroy)(AutolangProgram *);
typedef int (*pfn_al_program_is_valid)(AutolangProgram *);
typedef char *(*pfn_al_program_run_json)(AutolangProgram *, const char *, const char *, AutolangCancelToken *);
typedef char *(*pfn_al_program_call_json)(AutolangProgram *, const char *, const char *, const char *, AutolangCancelToken *);
typedef char *(*pfn_al_program_call_named_json)(AutolangProgram *, const char *, const char *, const char *, AutolangCancelToken *);
typedef char *(*pfn_al_program_dry_run_json)(AutolangProgram *, const char *, const char *, AutolangCancelToken *);
typedef char *(*pfn_al_program_introspect_json)(AutolangProgram *);
typedef char *(*pfn_al_program_get_counters_json)(AutolangProgram *);
typedef AutolangProgramFunction *(*pfn_al_program_get_function)(AutolangProgram *, const char *, int32_t);
typedef AutolangProgramFunction *(*pfn_al_program_get_function_by_id)(AutolangProgram *, uint32_t);
typedef void (*pfn_al_program_function_destroy)(AutolangProgramFunction *);
typedef int (*pfn_al_program_function_is_valid)(AutolangProgramFunction *);
typedef char *(*pfn_al_program_function_info_json)(AutolangProgramFunction *);
typedef char *(*pfn_al_program_function_call_json)(AutolangProgramFunction *, const char *, const char *, AutolangCancelToken *);
typedef char *(*pfn_al_program_function_call_named_json)(AutolangProgramFunction *, const char *, const char *, AutolangCancelToken *);
typedef char *(*pfn_al_program_run_value_json)(AutolangProgram *, const char *, const char *, AutolangCancelToken *);
typedef char *(*pfn_al_program_call_value_json)(AutolangProgram *, const char *, const char *, const char *, AutolangCancelToken *);
typedef char *(*pfn_al_program_function_call_value_json)(AutolangProgramFunction *, const char *, const char *, AutolangCancelToken *);
typedef char *(*pfn_al_program_run_batch_json)(AutolangProgram *, const char *, const char *, AutolangCancelToken *);
typedef char *(*pfn_al_program_call_batch_json)(AutolangProgram *, const char *, const char *, const char *, AutolangCancelToken *);
typedef char *(*pfn_al_program_function_call_batch_json)(AutolangProgramFunction *, const char *, const char *, AutolangCancelToken *);
typedef int (*pfn_al_program_function_call_fast_f64_2)(AutolangProgramFunction *, double, double, int, AlValueKind *, double *, int64_t *, char **, char **);
typedef int (*pfn_al_program_function_call_fast_i64_2)(AutolangProgramFunction *, int64_t, int64_t, AlValueKind *, int64_t *, double *, char **, char **);
typedef int (*pfn_al_program_function_call_batch_f64_2)(AutolangProgramFunction *, const double *, const double *, int, size_t, int, uint64_t, uint32_t, AutolangCancelToken *, double *, int64_t *, uint8_t *, uint8_t *, size_t *, size_t *, size_t *, char **, char **);

#define AL_FN_LIST(X) \
    X(al_compiler_create) \
    X(al_compiler_destroy) \
    X(al_compiler_set_host_object_destructor) \
    X(al_string_free) \
    X(al_compiler_compile) \
    X(al_compiler_run) \
    X(al_compiler_compile_and_run) \
    X(al_compiler_refresh) \
    X(al_compiler_load_builtin_libraries) \
    X(al_compiler_get_output) \
    X(al_compiler_set_output) \
    X(al_compiler_clear_output) \
    X(al_compiler_has_error) \
    X(al_compiler_has_exception) \
    X(al_compiler_get_exception_message) \
    X(al_compiler_get_exception_json) \
    X(al_compiler_throw_exception) \
    X(al_compiler_set_on_error) \
    X(al_compiler_set_on_warning) \
    X(al_compiler_set_strict_mode) \
    X(al_compiler_get_strict_mode) \
    X(al_compiler_set_kotlin_compat) \
    X(al_compiler_set_show_warnings) \
    X(al_compiler_get_show_warnings) \
    X(al_compiler_set_allow_implicit_var_declaration) \
    X(al_compiler_get_allow_implicit_var_declaration) \
    X(al_compiler_set_main_source_config) \
    X(al_compiler_set_limit_opcode_count) \
    X(al_compiler_get_limit_opcode_count) \
    X(al_compiler_set_max_managed_memory) \
    X(al_compiler_get_max_managed_memory) \
    X(al_compiler_get_current_managed_memory) \
    X(al_compiler_set_enable_gc) \
    X(al_compiler_get_enable_gc) \
    X(al_compiler_collect_garbage) \
    X(al_compiler_set_keep_alive_after_run) \
    X(al_compiler_get_keep_alive_after_run) \
    X(al_compiler_is_program_alive) \
    X(al_compiler_release_program) \
    X(al_compiler_call_function) \
    X(al_compiler_call_function_by_id) \
    X(al_compiler_call_held_function) \
    X(al_notifier_hold_function) \
    X(al_compiler_drop_function) \
    X(al_compiler_is_function_held) \
    X(al_compiler_get_held_function_param_count) \
    X(al_notifier_get_compiler) \
    X(al_compiler_set_execution_timeout_ms) \
    X(al_compiler_get_execution_timeout_ms) \
    X(al_compiler_clear_domain_rules) \
    X(al_compiler_add_domain_rule) \
    X(al_compiler_apply_domain_rules) \
    X(al_compiler_set_allow_file_read) \
    X(al_compiler_set_allow_file_write) \
    X(al_compiler_set_allow_file_delete) \
    X(al_compiler_clear_path_rules) \
    X(al_compiler_add_path_rule) \
    X(al_compiler_apply_path_rules) \
    X(al_compiler_set_file_base_path) \
    X(al_compiler_register_builtin_library) \
    X(al_obj_get_kind) \
    X(al_obj_get_class_id) \
    X(al_obj_get_class_name) \
    X(al_obj_as_int) \
    X(al_obj_as_float) \
    X(al_obj_as_bool) \
    X(al_obj_as_char) \
    X(al_obj_as_string) \
    X(al_obj_as_bytes) \
    X(al_obj_as_json_string) \
    X(al_obj_as_host_handle) \
    X(al_obj_array_len) \
    X(al_obj_array_storage_kind) \
    X(al_obj_array_get_int) \
    X(al_obj_array_get_float) \
    X(al_obj_array_get_obj) \
    X(al_obj_set_copy_items) \
    X(al_obj_map_copy_entries) \
    X(al_obj_free_temp_list) \
    X(al_obj_member_count) \
    X(al_obj_member_get_at) \
    X(al_notifier_create_null) \
    X(al_notifier_create_int) \
    X(al_notifier_create_float) \
    X(al_notifier_create_bool) \
    X(al_notifier_create_char) \
    X(al_notifier_create_string) \
    X(al_notifier_create_bytes) \
    X(al_notifier_create_json_from_string) \
    X(al_notifier_create_host_object) \
    X(al_notifier_create_array) \
    X(al_notifier_array_add) \
    X(al_notifier_create_set) \
    X(al_notifier_set_add) \
    X(al_notifier_create_map) \
    X(al_notifier_map_put) \
    X(al_notifier_create_class_object) \
    X(al_notifier_class_object_set_member) \
    X(al_notifier_release) \
    X(al_notifier_throw_exception) \
    X(al_notifier_has_exception) \
    X(al_notifier_get_class_kind) \
    X(al_notifier_get_class_name) \
    X(al_notifier_get_generic_info) \
    X(al_notifier_get_class_member_count) \
    X(al_notifier_get_class_member_info) \
    X(al_compiler_is_available_type) \
    X(al_compiler_is_available_function) \
    X(al_compiler_is_available_class) \
    X(al_compiler_is_available_global_variable) \
    X(al_compiler_get_libraries_json) \
    X(al_compiler_get_classes_json) \
    X(al_compiler_get_functions_json) \
    X(al_compiler_get_diagnostics_json) \
    X(al_compiler_clear_diagnostics) \
    X(al_compiler_check_script_json) \
    X(al_compiler_check_script_with_path_json) \
    X(al_compiler_get_script_symbols_json) \
    X(al_compiler_get_script_symbols_with_path_json) \
    X(al_compiler_type_of_json) \
    X(al_compiler_scope_at_json) \
    X(al_compiler_analyze_json) \
    X(al_compiler_analyze_project_json) \
    X(al_compiler_dispose_analysis) \
    X(al_compiler_get_type_at_position_json) \
    X(al_compiler_get_definition_at_position_json) \
    X(al_compiler_find_references_json) \
    X(al_compiler_prepare_rename_json) \
    X(al_compiler_get_rename_edits_json) \
    X(al_compiler_get_completions_json) \
    X(al_compiler_get_signature_help_json) \
    X(al_compiler_get_execution_report_json) \
    X(al_compiler_set_collect_detailed_metrics) \
    X(al_compiler_get_collect_detailed_metrics) \
    X(al_compiler_set_max_native_calls) \
    X(al_compiler_clear_max_native_calls) \
    X(al_compiler_has_max_native_calls) \
    X(al_compiler_set_native_function_limit) \
    X(al_compiler_clear_native_call_limits) \
    X(al_compiler_set_native_call_limits_json) \
    X(al_compiler_request_cancel) \
    X(al_compiler_reset_cancel) \
    X(al_compiler_is_cancelled) \
    X(al_compiler_export_api_schema_json) \
    X(al_compiler_export_api_markdown) \
    X(al_compiler_export_compact_schema) \
    X(al_compiler_get_structured_diagnostics_json) \
    X(al_cancel_token_create) \
    X(al_cancel_token_destroy) \
    X(al_cancel_token_cancel) \
    X(al_cancel_token_reset) \
    X(al_cancel_token_is_cancelled) \
    X(al_compiler_run_with_token) \
    X(al_compiler_compile_and_run_with_token) \
    X(al_compiler_set_trace_config_json) \
    X(al_compiler_get_execution_trace_json) \
    X(al_compiler_clear_execution_trace) \
    X(al_compiler_register_native_metadata_json) \
    X(al_compiler_clear_native_metadata) \
    X(al_compiler_set_capability_policy_json) \
    X(al_compiler_allow_capability) \
    X(al_compiler_clear_capability_policy) \
    X(al_compiler_get_dependencies_json) \
    X(al_compiler_analyze_dependencies_json) \
    X(al_compiler_get_required_capabilities_json) \
    X(al_compiler_get_side_effects_json) \
    X(al_compiler_dispose_analysis_by_id) \
    X(al_compiler_set_native_mock_json) \
    X(al_compiler_clear_native_mocks) \
    X(al_compiler_dry_run_json) \
    X(al_format_source) \
    X(al_format_range) \
    X(al_compiler_lint_json) \
    X(al_compiler_get_code_actions_json) \
    X(al_compiler_compile_program) \
    X(al_program_destroy) \
    X(al_program_is_valid) \
    X(al_program_run_json) \
    X(al_program_call_json) \
    X(al_program_call_named_json) \
    X(al_program_dry_run_json) \
    X(al_program_introspect_json) \
    X(al_program_get_counters_json) \
    X(al_program_get_function) \
    X(al_program_get_function_by_id) \
    X(al_program_function_destroy) \
    X(al_program_function_is_valid) \
    X(al_program_function_info_json) \
    X(al_program_function_call_json) \
    X(al_program_function_call_named_json) \
    X(al_program_run_value_json) \
    X(al_program_call_value_json) \
    X(al_program_function_call_value_json) \
    X(al_program_run_batch_json) \
    X(al_program_call_batch_json) \
    X(al_program_function_call_batch_json) \
    X(al_program_function_call_fast_f64_2) \
    X(al_program_function_call_fast_i64_2) \
    X(al_program_function_call_batch_f64_2)

#define DECLARE_FN_PTR(name) static pfn_##name g_##name = NULL;
AL_FN_LIST(DECLARE_FN_PTR)
#undef DECLARE_FN_PTR

const char *al_cabi_init_from_handle(void *hmodule) {
    HMODULE mod = (HMODULE)hmodule;
    if (!mod) {
        return "null module handle";
    }
#define LOAD_FN(name) \
    g_##name = (pfn_##name)GetProcAddress(mod, #name); \
    if (!g_##name) { \
        return #name; \
    }
    AL_FN_LIST(LOAD_FN)
#undef LOAD_FN
    return NULL;
}

AutolangCompiler *al_compiler_create(const char *a) { return g_al_compiler_create ? g_al_compiler_create(a) : NULL; }
void al_compiler_destroy(AutolangCompiler *a) { if (g_al_compiler_destroy) g_al_compiler_destroy(a); }
void al_compiler_set_host_object_destructor(AutolangCompiler *a, AlHandleReleaseCallback b) { if (g_al_compiler_set_host_object_destructor) g_al_compiler_set_host_object_destructor(a, b); }
void al_string_free(char *a) { if (g_al_string_free) g_al_string_free(a); }

int al_compiler_compile(AutolangCompiler *a, const char *b, const char *c) { return g_al_compiler_compile ? g_al_compiler_compile(a, b, c) : 0; }
int al_compiler_run(AutolangCompiler *a) { return g_al_compiler_run ? g_al_compiler_run(a) : 0; }
int al_compiler_compile_and_run(AutolangCompiler *a, const char *b, const char *c) { return g_al_compiler_compile_and_run ? g_al_compiler_compile_and_run(a, b, c) : 0; }
void al_compiler_refresh(AutolangCompiler *a) { if (g_al_compiler_refresh) g_al_compiler_refresh(a); }
void al_compiler_load_builtin_libraries(AutolangCompiler *a) { if (g_al_compiler_load_builtin_libraries) g_al_compiler_load_builtin_libraries(a); }

char *al_compiler_get_output(AutolangCompiler *a) { return g_al_compiler_get_output ? g_al_compiler_get_output(a) : NULL; }
void al_compiler_set_output(AutolangCompiler *a, const char *b) { if (g_al_compiler_set_output) g_al_compiler_set_output(a, b); }
void al_compiler_clear_output(AutolangCompiler *a) { if (g_al_compiler_clear_output) g_al_compiler_clear_output(a); }

int al_compiler_has_error(AutolangCompiler *a) { return g_al_compiler_has_error ? g_al_compiler_has_error(a) : 0; }
int al_compiler_has_exception(AutolangCompiler *a) { return g_al_compiler_has_exception ? g_al_compiler_has_exception(a) : 0; }
char *al_compiler_get_exception_message(AutolangCompiler *a) { return g_al_compiler_get_exception_message ? g_al_compiler_get_exception_message(a) : NULL; }
char *al_compiler_get_exception_json(AutolangCompiler *a) { return g_al_compiler_get_exception_json ? g_al_compiler_get_exception_json(a) : NULL; }
void al_compiler_throw_exception(AutolangCompiler *a, const char *b) { if (g_al_compiler_throw_exception) g_al_compiler_throw_exception(a, b); }
void al_compiler_set_on_error(AutolangCompiler *a, uintptr_t b, AlLogCallback c, AlHandleReleaseCallback d) { if (g_al_compiler_set_on_error) g_al_compiler_set_on_error(a, b, c, d); }
void al_compiler_set_on_warning(AutolangCompiler *a, uintptr_t b, AlLogCallback c, AlHandleReleaseCallback d) { if (g_al_compiler_set_on_warning) g_al_compiler_set_on_warning(a, b, c, d); }

void al_compiler_set_strict_mode(AutolangCompiler *a, int b) { if (g_al_compiler_set_strict_mode) g_al_compiler_set_strict_mode(a, b); }
int al_compiler_get_strict_mode(AutolangCompiler *a) { return g_al_compiler_get_strict_mode ? g_al_compiler_get_strict_mode(a) : 0; }
void al_compiler_set_kotlin_compat(AutolangCompiler *a, int b) { if (g_al_compiler_set_kotlin_compat) g_al_compiler_set_kotlin_compat(a, b); }
void al_compiler_set_show_warnings(AutolangCompiler *a, int b) { if (g_al_compiler_set_show_warnings) g_al_compiler_set_show_warnings(a, b); }
int al_compiler_get_show_warnings(AutolangCompiler *a) { return g_al_compiler_get_show_warnings ? g_al_compiler_get_show_warnings(a) : 0; }
void al_compiler_set_allow_implicit_var_declaration(AutolangCompiler *a, int b) { if (g_al_compiler_set_allow_implicit_var_declaration) g_al_compiler_set_allow_implicit_var_declaration(a, b); }
int al_compiler_get_allow_implicit_var_declaration(AutolangCompiler *a) { return g_al_compiler_get_allow_implicit_var_declaration ? g_al_compiler_get_allow_implicit_var_declaration(a) : 0; }
void al_compiler_set_main_source_config(AutolangCompiler *a, int b, int c) { if (g_al_compiler_set_main_source_config) g_al_compiler_set_main_source_config(a, b, c); }

void al_compiler_set_limit_opcode_count(AutolangCompiler *a, uint32_t b) { if (g_al_compiler_set_limit_opcode_count) g_al_compiler_set_limit_opcode_count(a, b); }
uint32_t al_compiler_get_limit_opcode_count(AutolangCompiler *a) { return g_al_compiler_get_limit_opcode_count ? g_al_compiler_get_limit_opcode_count(a) : 0; }
void al_compiler_set_max_managed_memory(AutolangCompiler *a, size_t b) { if (g_al_compiler_set_max_managed_memory) g_al_compiler_set_max_managed_memory(a, b); }
size_t al_compiler_get_max_managed_memory(AutolangCompiler *a) { return g_al_compiler_get_max_managed_memory ? g_al_compiler_get_max_managed_memory(a) : 0; }
size_t al_compiler_get_current_managed_memory(AutolangCompiler *a) { return g_al_compiler_get_current_managed_memory ? g_al_compiler_get_current_managed_memory(a) : 0; }
void al_compiler_set_enable_gc(AutolangCompiler *a, int b) { if (g_al_compiler_set_enable_gc) g_al_compiler_set_enable_gc(a, b); }
int al_compiler_get_enable_gc(AutolangCompiler *a) { return g_al_compiler_get_enable_gc ? g_al_compiler_get_enable_gc(a) : 0; }
size_t al_compiler_collect_garbage(AutolangCompiler *a) { return g_al_compiler_collect_garbage ? g_al_compiler_collect_garbage(a) : 0; }
void al_compiler_set_keep_alive_after_run(AutolangCompiler *a, int b) { if (g_al_compiler_set_keep_alive_after_run) g_al_compiler_set_keep_alive_after_run(a, b); }
int al_compiler_get_keep_alive_after_run(AutolangCompiler *a) { return g_al_compiler_get_keep_alive_after_run ? g_al_compiler_get_keep_alive_after_run(a) : 0; }
int al_compiler_is_program_alive(AutolangCompiler *a) { return g_al_compiler_is_program_alive ? g_al_compiler_is_program_alive(a) : 0; }
char *al_compiler_release_program(AutolangCompiler *a) { return g_al_compiler_release_program ? g_al_compiler_release_program(a) : NULL; }
AlCallStatus al_compiler_call_function(AutolangCompiler *a, const char *b, uint32_t c, uintptr_t d, AlHostArgumentCallback e, AlHostReturnCallback f, char **g, char **h) { return g_al_compiler_call_function ? g_al_compiler_call_function(a, b, c, d, e, f, g, h) : AL_CALL_INVALID; }
AlCallStatus al_compiler_call_function_by_id(AutolangCompiler *a, uint32_t b, uint32_t c, uintptr_t d, AlHostArgumentCallback e, AlHostReturnCallback f, char **g, char **h) { return g_al_compiler_call_function_by_id ? g_al_compiler_call_function_by_id(a, b, c, d, e, f, g, h) : AL_CALL_INVALID; }
AlCallStatus al_compiler_call_held_function(AutolangCompiler *a, uint64_t b, uint32_t c, uintptr_t d, AlHostArgumentCallback e, AlHostReturnCallback f, char **g, char **h) { return g_al_compiler_call_held_function ? g_al_compiler_call_held_function(a, b, c, d, e, f, g, h) : AL_CALL_INVALID; }
uint64_t al_notifier_hold_function(AutolangNotifier *a, AutolangObject *b) { return g_al_notifier_hold_function ? g_al_notifier_hold_function(a, b) : 0; }
void al_compiler_drop_function(AutolangCompiler *a, uint64_t b) { if (g_al_compiler_drop_function) g_al_compiler_drop_function(a, b); }
int al_compiler_is_function_held(AutolangCompiler *a, uint64_t b) { return g_al_compiler_is_function_held ? g_al_compiler_is_function_held(a, b) : 0; }
int al_compiler_get_held_function_param_count(AutolangCompiler *a, uint64_t b) { return g_al_compiler_get_held_function_param_count ? g_al_compiler_get_held_function_param_count(a, b) : -1; }
AutolangCompiler *al_notifier_get_compiler(AutolangNotifier *a) { return g_al_notifier_get_compiler ? g_al_notifier_get_compiler(a) : NULL; }
void al_compiler_set_execution_timeout_ms(AutolangCompiler *a, uint32_t b) { if (g_al_compiler_set_execution_timeout_ms) g_al_compiler_set_execution_timeout_ms(a, b); }
uint32_t al_compiler_get_execution_timeout_ms(AutolangCompiler *a) { return g_al_compiler_get_execution_timeout_ms ? g_al_compiler_get_execution_timeout_ms(a) : 0; }

void al_compiler_clear_domain_rules(AutolangCompiler *a) { if (g_al_compiler_clear_domain_rules) g_al_compiler_clear_domain_rules(a); }
void al_compiler_add_domain_rule(AutolangCompiler *a, int b, const char *c) { if (g_al_compiler_add_domain_rule) g_al_compiler_add_domain_rule(a, b, c); }
void al_compiler_apply_domain_rules(AutolangCompiler *a) { if (g_al_compiler_apply_domain_rules) g_al_compiler_apply_domain_rules(a); }
void al_compiler_set_allow_file_read(AutolangCompiler *a, int b) { if (g_al_compiler_set_allow_file_read) g_al_compiler_set_allow_file_read(a, b); }
void al_compiler_set_allow_file_write(AutolangCompiler *a, int b) { if (g_al_compiler_set_allow_file_write) g_al_compiler_set_allow_file_write(a, b); }
void al_compiler_set_allow_file_delete(AutolangCompiler *a, int b) { if (g_al_compiler_set_allow_file_delete) g_al_compiler_set_allow_file_delete(a, b); }
void al_compiler_clear_path_rules(AutolangCompiler *a) { if (g_al_compiler_clear_path_rules) g_al_compiler_clear_path_rules(a); }
void al_compiler_add_path_rule(AutolangCompiler *a, int b, const char *c) { if (g_al_compiler_add_path_rule) g_al_compiler_add_path_rule(a, b, c); }
void al_compiler_apply_path_rules(AutolangCompiler *a) { if (g_al_compiler_apply_path_rules) g_al_compiler_apply_path_rules(a); }
void al_compiler_set_file_base_path(AutolangCompiler *a, const char *b) { if (g_al_compiler_set_file_base_path) g_al_compiler_set_file_base_path(a, b); }

int al_compiler_register_builtin_library(
    AutolangCompiler *a, const char *b, const char *c, int d, int e, int f,
    const AlNativeFuncEntry *g, size_t h, AlNativeInvokeCallback i, AlHandleReleaseCallback j) {
    return g_al_compiler_register_builtin_library ? g_al_compiler_register_builtin_library(a, b, c, d, e, f, g, h, i, j) : 0;
}

AlValueKind al_obj_get_kind(AutolangNotifier *a, AutolangObject *b) { return g_al_obj_get_kind ? g_al_obj_get_kind(a, b) : AL_KIND_UNKNOWN; }
uint32_t al_obj_get_class_id(AutolangObject *a) { return g_al_obj_get_class_id ? g_al_obj_get_class_id(a) : 0; }
char *al_obj_get_class_name(AutolangNotifier *a, AutolangObject *b) { return g_al_obj_get_class_name ? g_al_obj_get_class_name(a, b) : NULL; }
int64_t al_obj_as_int(AutolangObject *a) { return g_al_obj_as_int ? g_al_obj_as_int(a) : 0; }
double al_obj_as_float(AutolangObject *a) { return g_al_obj_as_float ? g_al_obj_as_float(a) : 0.0; }
int al_obj_as_bool(AutolangObject *a) { return g_al_obj_as_bool ? g_al_obj_as_bool(a) : 0; }
uint32_t al_obj_as_char(AutolangObject *a) { return g_al_obj_as_char ? g_al_obj_as_char(a) : 0; }
const char *al_obj_as_string(AutolangObject *a, size_t *b) { return g_al_obj_as_string ? g_al_obj_as_string(a, b) : NULL; }
const uint8_t *al_obj_as_bytes(AutolangObject *a, size_t *b) { return g_al_obj_as_bytes ? g_al_obj_as_bytes(a, b) : NULL; }
char *al_obj_as_json_string(AutolangObject *a, size_t *b) { return g_al_obj_as_json_string ? g_al_obj_as_json_string(a, b) : NULL; }
uintptr_t al_obj_as_host_handle(AutolangObject *a) { return g_al_obj_as_host_handle ? g_al_obj_as_host_handle(a) : 0; }

size_t al_obj_array_len(AutolangObject *a) { return g_al_obj_array_len ? g_al_obj_array_len(a) : 0; }
AlValueKind al_obj_array_storage_kind(AutolangObject *a) { return g_al_obj_array_storage_kind ? g_al_obj_array_storage_kind(a) : AL_KIND_UNKNOWN; }
int64_t al_obj_array_get_int(AutolangObject *a, size_t b) { return g_al_obj_array_get_int ? g_al_obj_array_get_int(a, b) : 0; }
double al_obj_array_get_float(AutolangObject *a, size_t b) { return g_al_obj_array_get_float ? g_al_obj_array_get_float(a, b) : 0.0; }
AutolangObject *al_obj_array_get_obj(AutolangObject *a, size_t b) { return g_al_obj_array_get_obj ? g_al_obj_array_get_obj(a, b) : NULL; }

int al_obj_set_copy_items(AutolangNotifier *a, AutolangObject *b, AutolangObject ***c, size_t *d, int *e) { return g_al_obj_set_copy_items ? g_al_obj_set_copy_items(a, b, c, d, e) : 0; }
int al_obj_map_copy_entries(AutolangNotifier *a, AutolangObject *b, AutolangObject ***c, AutolangObject ***d, size_t *e, int *f) { return g_al_obj_map_copy_entries ? g_al_obj_map_copy_entries(a, b, c, d, e, f) : 0; }
void al_obj_free_temp_list(AutolangNotifier *a, AutolangObject **b, size_t c, int d) { if (g_al_obj_free_temp_list) g_al_obj_free_temp_list(a, b, c, d); }

size_t al_obj_member_count(AutolangNotifier *a, AutolangObject *b) { return g_al_obj_member_count ? g_al_obj_member_count(a, b) : 0; }
int al_obj_member_get_at(AutolangNotifier *a, AutolangObject *b, size_t c, const char **d, size_t *e, AutolangObject **f) { return g_al_obj_member_get_at ? g_al_obj_member_get_at(a, b, c, d, e, f) : 0; }

AutolangObject *al_notifier_create_null(AutolangNotifier *a) { return g_al_notifier_create_null ? g_al_notifier_create_null(a) : NULL; }
AutolangObject *al_notifier_create_int(AutolangNotifier *a, int64_t b) { return g_al_notifier_create_int ? g_al_notifier_create_int(a, b) : NULL; }
AutolangObject *al_notifier_create_float(AutolangNotifier *a, double b) { return g_al_notifier_create_float ? g_al_notifier_create_float(a, b) : NULL; }
AutolangObject *al_notifier_create_bool(AutolangNotifier *a, int b) { return g_al_notifier_create_bool ? g_al_notifier_create_bool(a, b) : NULL; }
AutolangObject *al_notifier_create_char(AutolangNotifier *a, uint32_t b) { return g_al_notifier_create_char ? g_al_notifier_create_char(a, b) : NULL; }
AutolangObject *al_notifier_create_string(AutolangNotifier *a, const char *b, size_t c) { return g_al_notifier_create_string ? g_al_notifier_create_string(a, b, c) : NULL; }
AutolangObject *al_notifier_create_bytes(AutolangNotifier *a, const uint8_t *b, size_t c) { return g_al_notifier_create_bytes ? g_al_notifier_create_bytes(a, b, c) : NULL; }
AutolangObject *al_notifier_create_json_from_string(AutolangNotifier *a, const char *b, size_t c) { return g_al_notifier_create_json_from_string ? g_al_notifier_create_json_from_string(a, b, c) : NULL; }
AutolangObject *al_notifier_create_host_object(AutolangNotifier *a, uint32_t b, uintptr_t c) { return g_al_notifier_create_host_object ? g_al_notifier_create_host_object(a, b, c) : NULL; }

AutolangObject *al_notifier_create_array(AutolangNotifier *a, uint32_t b, uint32_t c, int d) { return g_al_notifier_create_array ? g_al_notifier_create_array(a, b, c, d) : NULL; }
void al_notifier_array_add(AutolangNotifier *a, AutolangObject *b, AutolangObject *c) { if (g_al_notifier_array_add) g_al_notifier_array_add(a, b, c); }

AutolangObject *al_notifier_create_set(AutolangNotifier *a, uint32_t b, uint32_t c, int d) { return g_al_notifier_create_set ? g_al_notifier_create_set(a, b, c, d) : NULL; }
void al_notifier_set_add(AutolangNotifier *a, AutolangObject *b, AutolangObject *c, uint32_t d, int e) { if (g_al_notifier_set_add) g_al_notifier_set_add(a, b, c, d, e); }

AutolangObject *al_notifier_create_map(AutolangNotifier *a, uint32_t b, uint32_t c, int d) { return g_al_notifier_create_map ? g_al_notifier_create_map(a, b, c, d) : NULL; }
void al_notifier_map_put(AutolangNotifier *a, AutolangObject *b, AutolangObject *c, AutolangObject *d, uint32_t e, int f) { if (g_al_notifier_map_put) g_al_notifier_map_put(a, b, c, d, e, f); }

AutolangObject *al_notifier_create_class_object(AutolangNotifier *a, uint32_t b) { return g_al_notifier_create_class_object ? g_al_notifier_create_class_object(a, b) : NULL; }
void al_notifier_class_object_set_member(AutolangObject *a, size_t b, AutolangObject *c) { if (g_al_notifier_class_object_set_member) g_al_notifier_class_object_set_member(a, b, c); }

void al_notifier_release(AutolangNotifier *a, AutolangObject *b) { if (g_al_notifier_release) g_al_notifier_release(a, b); }
void al_notifier_throw_exception(AutolangNotifier *a, const char *b) { if (g_al_notifier_throw_exception) g_al_notifier_throw_exception(a, b); }
int al_notifier_has_exception(AutolangNotifier *a) { return g_al_notifier_has_exception ? g_al_notifier_has_exception(a) : 0; }

AlValueKind al_notifier_get_class_kind(AutolangNotifier *a, uint32_t b) { return g_al_notifier_get_class_kind ? g_al_notifier_get_class_kind(a, b) : AL_KIND_UNKNOWN; }
char *al_notifier_get_class_name(AutolangNotifier *a, uint32_t b) { return g_al_notifier_get_class_name ? g_al_notifier_get_class_name(a, b) : NULL; }
int al_notifier_get_generic_info(AutolangNotifier *a, uint32_t b, uint32_t *c, int *d, uint32_t *e, int *f) { return g_al_notifier_get_generic_info ? g_al_notifier_get_generic_info(a, b, c, d, e, f) : 0; }
size_t al_notifier_get_class_member_count(AutolangNotifier *a, uint32_t b) { return g_al_notifier_get_class_member_count ? g_al_notifier_get_class_member_count(a, b) : 0; }
int al_notifier_get_class_member_info(AutolangNotifier *a, uint32_t b, size_t c, const char **d, size_t *e, size_t *f, uint32_t *g, int *h) { return g_al_notifier_get_class_member_info ? g_al_notifier_get_class_member_info(a, b, c, d, e, f, g, h) : 0; }

int al_compiler_is_available_type(AutolangCompiler *a, const char *b) { return g_al_compiler_is_available_type ? g_al_compiler_is_available_type(a, b) : 0; }
int al_compiler_is_available_function(AutolangCompiler *a, const char *b) { return g_al_compiler_is_available_function ? g_al_compiler_is_available_function(a, b) : 0; }
int al_compiler_is_available_class(AutolangCompiler *a, const char *b) { return g_al_compiler_is_available_class ? g_al_compiler_is_available_class(a, b) : 0; }
int al_compiler_is_available_global_variable(AutolangCompiler *a, const char *b) { return g_al_compiler_is_available_global_variable ? g_al_compiler_is_available_global_variable(a, b) : 0; }

char *al_compiler_get_libraries_json(AutolangCompiler *a) { return g_al_compiler_get_libraries_json ? g_al_compiler_get_libraries_json(a) : NULL; }
char *al_compiler_get_classes_json(AutolangCompiler *a) { return g_al_compiler_get_classes_json ? g_al_compiler_get_classes_json(a) : NULL; }
char *al_compiler_get_functions_json(AutolangCompiler *a) { return g_al_compiler_get_functions_json ? g_al_compiler_get_functions_json(a) : NULL; }
char *al_compiler_get_diagnostics_json(AutolangCompiler *a) { return g_al_compiler_get_diagnostics_json ? g_al_compiler_get_diagnostics_json(a) : NULL; }
void al_compiler_clear_diagnostics(AutolangCompiler *a) { if (g_al_compiler_clear_diagnostics) g_al_compiler_clear_diagnostics(a); }
char *al_compiler_check_script_json(AutolangCompiler *a, const char *b) { return g_al_compiler_check_script_json ? g_al_compiler_check_script_json(a, b) : NULL; }
char *al_compiler_check_script_with_path_json(AutolangCompiler *a, const char *b, const char *c) { return g_al_compiler_check_script_with_path_json ? g_al_compiler_check_script_with_path_json(a, b, c) : NULL; }
char *al_compiler_get_script_symbols_json(AutolangCompiler *a, const char *b) { return g_al_compiler_get_script_symbols_json ? g_al_compiler_get_script_symbols_json(a, b) : NULL; }
char *al_compiler_get_script_symbols_with_path_json(AutolangCompiler *a, const char *b, const char *c) { return g_al_compiler_get_script_symbols_with_path_json ? g_al_compiler_get_script_symbols_with_path_json(a, b, c) : NULL; }
char *al_compiler_type_of_json(AutolangCompiler *a, const char *b, uint32_t c, uint32_t d) { return g_al_compiler_type_of_json ? g_al_compiler_type_of_json(a, b, c, d) : NULL; }
char *al_compiler_scope_at_json(AutolangCompiler *a, const char *b, uint32_t c, uint32_t d) { return g_al_compiler_scope_at_json ? g_al_compiler_scope_at_json(a, b, c, d) : NULL; }

char *al_compiler_analyze_json(AutolangCompiler *a, const char *b, const char *c) { return g_al_compiler_analyze_json ? g_al_compiler_analyze_json(a, b, c) : NULL; }
char *al_compiler_analyze_project_json(AutolangCompiler *a, const char *b, const char *c) { return g_al_compiler_analyze_project_json ? g_al_compiler_analyze_project_json(a, b, c) : NULL; }
void al_compiler_dispose_analysis(AutolangCompiler *a) { if (g_al_compiler_dispose_analysis) g_al_compiler_dispose_analysis(a); }
char *al_compiler_get_type_at_position_json(AutolangCompiler *a, const char *b, uint32_t c, uint32_t d) { return g_al_compiler_get_type_at_position_json ? g_al_compiler_get_type_at_position_json(a, b, c, d) : NULL; }
char *al_compiler_get_definition_at_position_json(AutolangCompiler *a, const char *b, uint32_t c, uint32_t d) { return g_al_compiler_get_definition_at_position_json ? g_al_compiler_get_definition_at_position_json(a, b, c, d) : NULL; }
char *al_compiler_find_references_json(AutolangCompiler *a, const char *b, uint32_t c, uint32_t d, int e) { return g_al_compiler_find_references_json ? g_al_compiler_find_references_json(a, b, c, d, e) : NULL; }
char *al_compiler_prepare_rename_json(AutolangCompiler *a, const char *b, uint32_t c, uint32_t d) { return g_al_compiler_prepare_rename_json ? g_al_compiler_prepare_rename_json(a, b, c, d) : NULL; }
char *al_compiler_get_rename_edits_json(AutolangCompiler *a, const char *b, uint32_t c, uint32_t d, const char *e) { return g_al_compiler_get_rename_edits_json ? g_al_compiler_get_rename_edits_json(a, b, c, d, e) : NULL; }
char *al_compiler_get_completions_json(AutolangCompiler *a, const char *b, uint32_t c, uint32_t d) { return g_al_compiler_get_completions_json ? g_al_compiler_get_completions_json(a, b, c, d) : NULL; }
char *al_compiler_get_signature_help_json(AutolangCompiler *a, const char *b, uint32_t c, uint32_t d) { return g_al_compiler_get_signature_help_json ? g_al_compiler_get_signature_help_json(a, b, c, d) : NULL; }

char *al_compiler_get_execution_report_json(AutolangCompiler *a) { return g_al_compiler_get_execution_report_json ? g_al_compiler_get_execution_report_json(a) : NULL; }
void al_compiler_set_collect_detailed_metrics(AutolangCompiler *a, int b) { if (g_al_compiler_set_collect_detailed_metrics) g_al_compiler_set_collect_detailed_metrics(a, b); }
int al_compiler_get_collect_detailed_metrics(AutolangCompiler *a) { return g_al_compiler_get_collect_detailed_metrics ? g_al_compiler_get_collect_detailed_metrics(a) : 0; }
void al_compiler_set_max_native_calls(AutolangCompiler *a, uint64_t b) { if (g_al_compiler_set_max_native_calls) g_al_compiler_set_max_native_calls(a, b); }
void al_compiler_clear_max_native_calls(AutolangCompiler *a) { if (g_al_compiler_clear_max_native_calls) g_al_compiler_clear_max_native_calls(a); }
int al_compiler_has_max_native_calls(AutolangCompiler *a, uint64_t *b) { return g_al_compiler_has_max_native_calls ? g_al_compiler_has_max_native_calls(a, b) : 0; }
void al_compiler_set_native_function_limit(AutolangCompiler *a, const char *b, uint64_t c) { if (g_al_compiler_set_native_function_limit) g_al_compiler_set_native_function_limit(a, b, c); }
void al_compiler_clear_native_call_limits(AutolangCompiler *a) { if (g_al_compiler_clear_native_call_limits) g_al_compiler_clear_native_call_limits(a); }
char *al_compiler_set_native_call_limits_json(AutolangCompiler *a, const char *b) { return g_al_compiler_set_native_call_limits_json ? g_al_compiler_set_native_call_limits_json(a, b) : NULL; }
void al_compiler_request_cancel(AutolangCompiler *a) { if (g_al_compiler_request_cancel) g_al_compiler_request_cancel(a); }
void al_compiler_reset_cancel(AutolangCompiler *a) { if (g_al_compiler_reset_cancel) g_al_compiler_reset_cancel(a); }
int al_compiler_is_cancelled(AutolangCompiler *a) { return g_al_compiler_is_cancelled ? g_al_compiler_is_cancelled(a) : 0; }
char *al_compiler_export_api_schema_json(AutolangCompiler *a, const char *b) { return g_al_compiler_export_api_schema_json ? g_al_compiler_export_api_schema_json(a, b) : NULL; }
char *al_compiler_export_api_markdown(AutolangCompiler *a, const char *b) { return g_al_compiler_export_api_markdown ? g_al_compiler_export_api_markdown(a, b) : NULL; }
char *al_compiler_export_compact_schema(AutolangCompiler *a, const char *b) { return g_al_compiler_export_compact_schema ? g_al_compiler_export_compact_schema(a, b) : NULL; }
char *al_compiler_get_structured_diagnostics_json(AutolangCompiler *a) { return g_al_compiler_get_structured_diagnostics_json ? g_al_compiler_get_structured_diagnostics_json(a) : NULL; }
AutolangCancelToken *al_cancel_token_create(void) { return g_al_cancel_token_create ? g_al_cancel_token_create() : NULL; }
void al_cancel_token_destroy(AutolangCancelToken *a) { if (g_al_cancel_token_destroy) g_al_cancel_token_destroy(a); }
void al_cancel_token_cancel(AutolangCancelToken *a) { if (g_al_cancel_token_cancel) g_al_cancel_token_cancel(a); }
void al_cancel_token_reset(AutolangCancelToken *a) { if (g_al_cancel_token_reset) g_al_cancel_token_reset(a); }
int al_cancel_token_is_cancelled(AutolangCancelToken *a) { return g_al_cancel_token_is_cancelled ? g_al_cancel_token_is_cancelled(a) : 0; }
int al_compiler_run_with_token(AutolangCompiler *a, AutolangCancelToken *b) { return g_al_compiler_run_with_token ? g_al_compiler_run_with_token(a, b) : 0; }
int al_compiler_compile_and_run_with_token(AutolangCompiler *a, const char *b, const char *c, AutolangCancelToken *d) { return g_al_compiler_compile_and_run_with_token ? g_al_compiler_compile_and_run_with_token(a, b, c, d) : 0; }
void al_compiler_set_trace_config_json(AutolangCompiler *a, const char *b) { if (g_al_compiler_set_trace_config_json) g_al_compiler_set_trace_config_json(a, b); }
char *al_compiler_get_execution_trace_json(AutolangCompiler *a) { return g_al_compiler_get_execution_trace_json ? g_al_compiler_get_execution_trace_json(a) : NULL; }
void al_compiler_clear_execution_trace(AutolangCompiler *a) { if (g_al_compiler_clear_execution_trace) g_al_compiler_clear_execution_trace(a); }
char *al_compiler_register_native_metadata_json(AutolangCompiler *a, const char *b) { return g_al_compiler_register_native_metadata_json ? g_al_compiler_register_native_metadata_json(a, b) : NULL; }
void al_compiler_clear_native_metadata(AutolangCompiler *a) { if (g_al_compiler_clear_native_metadata) g_al_compiler_clear_native_metadata(a); }
char *al_compiler_set_capability_policy_json(AutolangCompiler *a, const char *b) { return g_al_compiler_set_capability_policy_json ? g_al_compiler_set_capability_policy_json(a, b) : NULL; }
void al_compiler_allow_capability(AutolangCompiler *a, const char *b) { if (g_al_compiler_allow_capability) g_al_compiler_allow_capability(a, b); }
void al_compiler_clear_capability_policy(AutolangCompiler *a) { if (g_al_compiler_clear_capability_policy) g_al_compiler_clear_capability_policy(a); }
char *al_compiler_get_dependencies_json(AutolangCompiler *a, uint64_t b) { return g_al_compiler_get_dependencies_json ? g_al_compiler_get_dependencies_json(a, b) : NULL; }
char *al_compiler_analyze_dependencies_json(AutolangCompiler *a, const char *b, const char *c) { return g_al_compiler_analyze_dependencies_json ? g_al_compiler_analyze_dependencies_json(a, b, c) : NULL; }
char *al_compiler_get_required_capabilities_json(AutolangCompiler *a, uint64_t b) { return g_al_compiler_get_required_capabilities_json ? g_al_compiler_get_required_capabilities_json(a, b) : NULL; }
char *al_compiler_get_side_effects_json(AutolangCompiler *a, uint64_t b) { return g_al_compiler_get_side_effects_json ? g_al_compiler_get_side_effects_json(a, b) : NULL; }
void al_compiler_dispose_analysis_by_id(AutolangCompiler *a, uint64_t b) { if (g_al_compiler_dispose_analysis_by_id) g_al_compiler_dispose_analysis_by_id(a, b); }
char *al_compiler_set_native_mock_json(AutolangCompiler *a, const char *b, const char *c) { return g_al_compiler_set_native_mock_json ? g_al_compiler_set_native_mock_json(a, b, c) : NULL; }
void al_compiler_clear_native_mocks(AutolangCompiler *a) { if (g_al_compiler_clear_native_mocks) g_al_compiler_clear_native_mocks(a); }
char *al_compiler_dry_run_json(AutolangCompiler *a, const char *b, const char *c, const char *d) { return g_al_compiler_dry_run_json ? g_al_compiler_dry_run_json(a, b, c, d) : NULL; }
char *al_format_source(const char *a, const char *b) { return g_al_format_source ? g_al_format_source(a, b) : NULL; }
char *al_format_range(const char *a, uint32_t b, uint32_t c, const char *d) { return g_al_format_range ? g_al_format_range(a, b, c, d) : NULL; }
char *al_compiler_lint_json(AutolangCompiler *a, const char *b, const char *c) { return g_al_compiler_lint_json ? g_al_compiler_lint_json(a, b, c) : NULL; }
char *al_compiler_get_code_actions_json(AutolangCompiler *a, const char *b, const char *c, uint32_t d, uint32_t e) { return g_al_compiler_get_code_actions_json ? g_al_compiler_get_code_actions_json(a, b, c, d, e) : NULL; }
AutolangProgram *al_compiler_compile_program(AutolangCompiler *a, const char *b, const char *c, const char *d, char **e) { return g_al_compiler_compile_program ? g_al_compiler_compile_program(a, b, c, d, e) : NULL; }
void al_program_destroy(AutolangProgram *a) { if (g_al_program_destroy) g_al_program_destroy(a); }
int al_program_is_valid(AutolangProgram *a) { return g_al_program_is_valid ? g_al_program_is_valid(a) : 0; }
char *al_program_run_json(AutolangProgram *a, const char *b, const char *c, AutolangCancelToken *d) { return g_al_program_run_json ? g_al_program_run_json(a, b, c, d) : NULL; }
char *al_program_call_json(AutolangProgram *a, const char *b, const char *c, const char *d, AutolangCancelToken *e) { return g_al_program_call_json ? g_al_program_call_json(a, b, c, d, e) : NULL; }
char *al_program_call_named_json(AutolangProgram *a, const char *b, const char *c, const char *d, AutolangCancelToken *e) { return g_al_program_call_named_json ? g_al_program_call_named_json(a, b, c, d, e) : NULL; }
char *al_program_dry_run_json(AutolangProgram *a, const char *b, const char *c, AutolangCancelToken *d) { return g_al_program_dry_run_json ? g_al_program_dry_run_json(a, b, c, d) : NULL; }
char *al_program_introspect_json(AutolangProgram *a) { return g_al_program_introspect_json ? g_al_program_introspect_json(a) : NULL; }
char *al_program_get_counters_json(AutolangProgram *a) { return g_al_program_get_counters_json ? g_al_program_get_counters_json(a) : NULL; }
AutolangProgramFunction *al_program_get_function(AutolangProgram *a, const char *b, int32_t c) { return g_al_program_get_function ? g_al_program_get_function(a, b, c) : NULL; }
AutolangProgramFunction *al_program_get_function_by_id(AutolangProgram *a, uint32_t b) { return g_al_program_get_function_by_id ? g_al_program_get_function_by_id(a, b) : NULL; }
void al_program_function_destroy(AutolangProgramFunction *a) { if (g_al_program_function_destroy) g_al_program_function_destroy(a); }
int al_program_function_is_valid(AutolangProgramFunction *a) { return g_al_program_function_is_valid ? g_al_program_function_is_valid(a) : 0; }
char *al_program_function_info_json(AutolangProgramFunction *a) { return g_al_program_function_info_json ? g_al_program_function_info_json(a) : NULL; }
char *al_program_function_call_json(AutolangProgramFunction *a, const char *b, const char *c, AutolangCancelToken *d) { return g_al_program_function_call_json ? g_al_program_function_call_json(a, b, c, d) : NULL; }
char *al_program_function_call_named_json(AutolangProgramFunction *a, const char *b, const char *c, AutolangCancelToken *d) { return g_al_program_function_call_named_json ? g_al_program_function_call_named_json(a, b, c, d) : NULL; }
char *al_program_run_value_json(AutolangProgram *a, const char *b, const char *c, AutolangCancelToken *d) { return g_al_program_run_value_json ? g_al_program_run_value_json(a, b, c, d) : NULL; }
char *al_program_call_value_json(AutolangProgram *a, const char *b, const char *c, const char *d, AutolangCancelToken *e) { return g_al_program_call_value_json ? g_al_program_call_value_json(a, b, c, d, e) : NULL; }
char *al_program_function_call_value_json(AutolangProgramFunction *a, const char *b, const char *c, AutolangCancelToken *d) { return g_al_program_function_call_value_json ? g_al_program_function_call_value_json(a, b, c, d) : NULL; }
char *al_program_run_batch_json(AutolangProgram *a, const char *b, const char *c, AutolangCancelToken *d) { return g_al_program_run_batch_json ? g_al_program_run_batch_json(a, b, c, d) : NULL; }
char *al_program_call_batch_json(AutolangProgram *a, const char *b, const char *c, const char *d, AutolangCancelToken *e) { return g_al_program_call_batch_json ? g_al_program_call_batch_json(a, b, c, d, e) : NULL; }
char *al_program_function_call_batch_json(AutolangProgramFunction *a, const char *b, const char *c, AutolangCancelToken *d) { return g_al_program_function_call_batch_json ? g_al_program_function_call_batch_json(a, b, c, d) : NULL; }
int al_program_function_call_fast_f64_2(AutolangProgramFunction *a, double b, double c, int d, AlValueKind *e, double *f, int64_t *g, char **h, char **i) { return g_al_program_function_call_fast_f64_2 ? g_al_program_function_call_fast_f64_2(a, b, c, d, e, f, g, h, i) : 0; }
int al_program_function_call_fast_i64_2(AutolangProgramFunction *a, int64_t b, int64_t c, AlValueKind *d, int64_t *e, double *f, char **g, char **h) { return g_al_program_function_call_fast_i64_2 ? g_al_program_function_call_fast_i64_2(a, b, c, d, e, f, g, h) : 0; }
int al_program_function_call_batch_f64_2(AutolangProgramFunction *a, const double *b, const double *c, int d, size_t e, int f, uint64_t g, uint32_t h, AutolangCancelToken *i, double *j, int64_t *k, uint8_t *l, uint8_t *m, size_t *n, size_t *o, size_t *p, char **q, char **r) { return g_al_program_function_call_batch_f64_2 ? g_al_program_function_call_batch_f64_2(a, b, c, d, e, f, g, h, i, j, k, l, m, n, o, p, q, r) : 0; }
