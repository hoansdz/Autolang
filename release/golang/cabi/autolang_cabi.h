#ifndef AUTOLANG_CABI_H
#define AUTOLANG_CABI_H

#include <stddef.h>
#include <stdint.h>

#if defined(_WIN32)
#if defined(AUTOLANG_CABI_BUILD_DLL)
#define AL_CABI_API __declspec(dllexport)
#else
#define AL_CABI_API
#endif
#else
#define AL_CABI_API
#endif

#ifdef __cplusplus
extern "C" {
#endif

typedef struct AutolangCompiler AutolangCompiler;
typedef struct AutolangNotifier AutolangNotifier;
typedef struct AutolangObject AutolangObject;

typedef enum AlValueKind {
	AL_KIND_NULL = 0,
	AL_KIND_INT = 1,
	AL_KIND_FLOAT = 2,
	AL_KIND_BOOL = 3,
	AL_KIND_CHAR = 4,
	AL_KIND_STRING = 5,
	AL_KIND_BYTES = 6,
	AL_KIND_JSON = 7,
	AL_KIND_ARRAY = 8,
	AL_KIND_SET = 9,
	AL_KIND_MAP = 10,
	AL_KIND_HOST_OBJECT = 11,
	AL_KIND_CLASS_OBJECT = 12,
	AL_KIND_FUNCTION = 13,
	AL_KIND_VOID = 14,
	AL_KIND_UNKNOWN = 15
} AlValueKind;

typedef void (*AlHandleReleaseCallback)(uintptr_t handle);
typedef void (*AlLogCallback)(uintptr_t handle, char *message, size_t len);
typedef AutolangObject *(*AlNativeInvokeCallback)(
    uintptr_t func_handle,
    AutolangNotifier *notifier,
    AutolangObject **args,
    uint32_t arg_size,
    int is_static,
    uint32_t return_class_id,
    int return_nullable);

/* Builds argument `index`, or throws through the notifier and returns NULL. */
typedef AutolangObject *(*AlHostArgumentCallback)(uintptr_t call,
                                                  AutolangNotifier *notifier,
                                                  uint32_t index,
                                                  uint32_t expected_class_id);
/* `value` is NULL when the function returns nothing, and is only guaranteed to
 * live until this callback returns. */
typedef void (*AlHostReturnCallback)(uintptr_t call, AutolangNotifier *notifier,
                                     AutolangObject *value);

typedef enum AlCallStatus {
	AL_CALL_OK = 0,
	/* The program threw while the call was running. */
	AL_CALL_EXCEPTION = 1,
	/* The call never started: no live program, unknown function... */
	AL_CALL_INVALID = 2
} AlCallStatus;

typedef struct AlNativeFuncEntry {
	const char *name;
	uintptr_t func_handle;
} AlNativeFuncEntry;

/* ---- Lifecycle & utility ---- */
AutolangCompiler *al_compiler_create(const char *config_json);
void al_compiler_destroy(AutolangCompiler *compiler);
void al_compiler_set_host_object_destructor(AutolangCompiler *compiler,
                                            AlHandleReleaseCallback cb);
void al_string_free(char *str);

/* ---- Compile & execute ---- */
int al_compiler_compile(AutolangCompiler *compiler, const char *path,
                        const char *data);
int al_compiler_run(AutolangCompiler *compiler);
int al_compiler_compile_and_run(AutolangCompiler *compiler, const char *path,
                                const char *data);
void al_compiler_refresh(AutolangCompiler *compiler);
void al_compiler_load_builtin_libraries(AutolangCompiler *compiler);

/* ---- Output ---- */
char *al_compiler_get_output(AutolangCompiler *compiler);
void al_compiler_set_output(AutolangCompiler *compiler, const char *output);
void al_compiler_clear_output(AutolangCompiler *compiler);

/* ---- Errors & exceptions ---- */
int al_compiler_has_error(AutolangCompiler *compiler);
int al_compiler_has_exception(AutolangCompiler *compiler);
char *al_compiler_get_exception_message(AutolangCompiler *compiler);
char *al_compiler_get_exception_json(AutolangCompiler *compiler);
void al_compiler_throw_exception(AutolangCompiler *compiler,
                                 const char *message);
void al_compiler_set_on_error(AutolangCompiler *compiler,
                              uintptr_t func_handle,
                              AlLogCallback cb,
                              AlHandleReleaseCallback release_cb);
void al_compiler_set_on_warning(AutolangCompiler *compiler,
                                uintptr_t func_handle,
                                AlLogCallback cb,
                                AlHandleReleaseCallback release_cb);

/* ---- Configuration & limits ---- */
void al_compiler_set_strict_mode(AutolangCompiler *compiler, int enable);
int al_compiler_get_strict_mode(AutolangCompiler *compiler);
void al_compiler_set_kotlin_compat(AutolangCompiler *compiler, int enable);
void al_compiler_set_show_warnings(AutolangCompiler *compiler, int enable);
int al_compiler_get_show_warnings(AutolangCompiler *compiler);
void al_compiler_set_allow_implicit_var_declaration(AutolangCompiler *compiler,
                                                    int enable);
int al_compiler_get_allow_implicit_var_declaration(AutolangCompiler *compiler);
void al_compiler_set_main_source_config(AutolangCompiler *compiler,
                                        int allow_lateinit,
                                        int allow_non_null_assertion);

void al_compiler_set_limit_opcode_count(AutolangCompiler *compiler,
                                        uint32_t count);
uint32_t al_compiler_get_limit_opcode_count(AutolangCompiler *compiler);
void al_compiler_set_max_managed_memory(AutolangCompiler *compiler,
                                        size_t limit);
size_t al_compiler_get_max_managed_memory(AutolangCompiler *compiler);
size_t al_compiler_get_current_managed_memory(AutolangCompiler *compiler);
void al_compiler_set_enable_gc(AutolangCompiler *compiler, int enable);
int al_compiler_get_enable_gc(AutolangCompiler *compiler);
size_t al_compiler_collect_garbage(AutolangCompiler *compiler);

/* ---- Calling into a program that already ran ---- */

/* Keeps globals and objects after a successful run, so the functions below can
 * be used. The program ends at the next compile/run/refresh/analysis, at
 * al_compiler_release_program, or when a call exceeds a limit. */
void al_compiler_set_keep_alive_after_run(AutolangCompiler *compiler,
                                          int enable);
int al_compiler_get_keep_alive_after_run(AutolangCompiler *compiler);
int al_compiler_is_program_alive(AutolangCompiler *compiler);
/* Returns NULL, or an error to free with al_string_free. */
char *al_compiler_release_program(AutolangCompiler *compiler);

/* `call` is passed back untouched to `arg_cb` and `ret_cb`. On failure *error
 * (and *exception_json for AL_CALL_EXCEPTION) is set and must be freed with
 * al_string_free. */
AlCallStatus al_compiler_call_function(AutolangCompiler *compiler,
                                       const char *name, uint32_t arg_count,
                                       uintptr_t call,
                                       AlHostArgumentCallback arg_cb,
                                       AlHostReturnCallback ret_cb,
                                       char **error, char **exception_json);
AlCallStatus al_compiler_call_function_by_id(AutolangCompiler *compiler,
                                             uint32_t function_id,
                                             uint32_t arg_count, uintptr_t call,
                                             AlHostArgumentCallback arg_cb,
                                             AlHostReturnCallback ret_cb,
                                             char **error,
                                             char **exception_json);
AlCallStatus al_compiler_call_held_function(AutolangCompiler *compiler,
                                            uint64_t function,
                                            uint32_t arg_count, uintptr_t call,
                                            AlHostArgumentCallback arg_cb,
                                            AlHostReturnCallback ret_cb,
                                            char **error,
                                            char **exception_json);

/* Keeps a function object for the host; 0 when it cannot be kept. */
uint64_t al_notifier_hold_function(AutolangNotifier *notifier,
                                   AutolangObject *obj);
/* Safe from any thread, as long as the compiler still exists. */
void al_compiler_drop_function(AutolangCompiler *compiler, uint64_t function);
int al_compiler_is_function_held(AutolangCompiler *compiler, uint64_t function);
int al_compiler_get_held_function_param_count(AutolangCompiler *compiler,
                                              uint64_t function);
/* The compiler this notifier belongs to. */
AutolangCompiler *al_notifier_get_compiler(AutolangNotifier *notifier);
void al_compiler_set_execution_timeout_ms(AutolangCompiler *compiler,
                                          uint32_t ms);
uint32_t al_compiler_get_execution_timeout_ms(AutolangCompiler *compiler);

/* ---- Security rules ---- */
void al_compiler_clear_domain_rules(AutolangCompiler *compiler);
void al_compiler_add_domain_rule(AutolangCompiler *compiler, int type,
                                 const char *value);
void al_compiler_apply_domain_rules(AutolangCompiler *compiler);
void al_compiler_set_allow_file_read(AutolangCompiler *compiler, int allow);
void al_compiler_set_allow_file_write(AutolangCompiler *compiler, int allow);
void al_compiler_set_allow_file_delete(AutolangCompiler *compiler, int allow);
void al_compiler_clear_path_rules(AutolangCompiler *compiler);
void al_compiler_add_path_rule(AutolangCompiler *compiler, int type,
                               const char *value);
void al_compiler_apply_path_rules(AutolangCompiler *compiler);
void al_compiler_set_file_base_path(AutolangCompiler *compiler,
                                    const char *path);

/* ---- Built-in library registration ---- */
int al_compiler_register_builtin_library(
    AutolangCompiler *compiler,
    const char *name,
    const char *header_source,
    int auto_import,
    int allow_lateinit,
    int allow_non_null_assertion,
    const AlNativeFuncEntry *entries,
    size_t entry_count,
    AlNativeInvokeCallback invoke_cb,
    AlHandleReleaseCallback release_cb);

/* ---- Object inspection (AutoLang -> Host) ---- */
AlValueKind al_obj_get_kind(AutolangNotifier *notifier, AutolangObject *obj);
uint32_t al_obj_get_class_id(AutolangObject *obj);
char *al_obj_get_class_name(AutolangNotifier *notifier,
                            AutolangObject *obj);
int64_t al_obj_as_int(AutolangObject *obj);
double al_obj_as_float(AutolangObject *obj);
int al_obj_as_bool(AutolangObject *obj);
uint32_t al_obj_as_char(AutolangObject *obj);
const char *al_obj_as_string(AutolangObject *obj, size_t *out_len);
const uint8_t *al_obj_as_bytes(AutolangObject *obj, size_t *out_len);
char *al_obj_as_json_string(AutolangObject *obj, size_t *out_len);
uintptr_t al_obj_as_host_handle(AutolangObject *obj);

/* Array */
size_t al_obj_array_len(AutolangObject *obj);
AlValueKind al_obj_array_storage_kind(AutolangObject *obj);
int64_t al_obj_array_get_int(AutolangObject *obj, size_t index);
double al_obj_array_get_float(AutolangObject *obj, size_t index);
AutolangObject *al_obj_array_get_obj(AutolangObject *obj, size_t index);

/* Set & Map */
int al_obj_set_copy_items(AutolangNotifier *notifier, AutolangObject *obj,
                          AutolangObject ***out_items, size_t *out_count,
                          int *out_needs_release);
int al_obj_map_copy_entries(AutolangNotifier *notifier, AutolangObject *obj,
                            AutolangObject ***out_keys,
                            AutolangObject ***out_vals,
                            size_t *out_count,
                            int *out_keys_need_release);
void al_obj_free_temp_list(AutolangNotifier *notifier,
                           AutolangObject **items, size_t count,
                           int release_items);

/* Class object members */
size_t al_obj_member_count(AutolangNotifier *notifier, AutolangObject *obj);
int al_obj_member_get_at(AutolangNotifier *notifier, AutolangObject *obj,
                         size_t index, const char **out_name,
                         size_t *out_name_len,
                         AutolangObject **out_value);

/* ---- Object construction & type metadata (Host -> AutoLang) ---- */
AutolangObject *al_notifier_create_null(AutolangNotifier *notifier);
AutolangObject *al_notifier_create_int(AutolangNotifier *notifier, int64_t v);
AutolangObject *al_notifier_create_float(AutolangNotifier *notifier, double v);
AutolangObject *al_notifier_create_bool(AutolangNotifier *notifier, int v);
AutolangObject *al_notifier_create_char(AutolangNotifier *notifier, uint32_t v);
AutolangObject *al_notifier_create_string(AutolangNotifier *notifier,
                                          const char *str, size_t len);
AutolangObject *al_notifier_create_bytes(AutolangNotifier *notifier,
                                         const uint8_t *data, size_t len);
AutolangObject *al_notifier_create_json_from_string(AutolangNotifier *notifier,
                                                    const char *json_str,
                                                    size_t len);
AutolangObject *al_notifier_create_host_object(AutolangNotifier *notifier,
                                               uint32_t class_id,
                                               uintptr_t handle);

AutolangObject *al_notifier_create_array(AutolangNotifier *notifier,
                                         uint32_t array_class_id,
                                         uint32_t elem_class_id,
                                         int elem_nullable);
void al_notifier_array_add(AutolangNotifier *notifier, AutolangObject *arr,
                           AutolangObject *elem);

AutolangObject *al_notifier_create_set(AutolangNotifier *notifier,
                                       uint32_t set_class_id,
                                       uint32_t elem_class_id,
                                       int elem_nullable);
void al_notifier_set_add(AutolangNotifier *notifier, AutolangObject *set_obj,
                         AutolangObject *elem, uint32_t elem_class_id,
                         int elem_nullable);

AutolangObject *al_notifier_create_map(AutolangNotifier *notifier,
                                       uint32_t map_class_id,
                                       uint32_t key_class_id,
                                       int key_nullable);
void al_notifier_map_put(AutolangNotifier *notifier, AutolangObject *map_obj,
                         AutolangObject *key, AutolangObject *val,
                         uint32_t key_class_id, int key_nullable);

AutolangObject *al_notifier_create_class_object(AutolangNotifier *notifier,
                                                uint32_t class_id);
void al_notifier_class_object_set_member(AutolangObject *obj, size_t pos,
                                         AutolangObject *val);

void al_notifier_release(AutolangNotifier *notifier, AutolangObject *obj);
void al_notifier_throw_exception(AutolangNotifier *notifier,
                                 const char *message);
int al_notifier_has_exception(AutolangNotifier *notifier);

AlValueKind al_notifier_get_class_kind(AutolangNotifier *notifier,
                                       uint32_t class_id);
char *al_notifier_get_class_name(AutolangNotifier *notifier,
                                 uint32_t class_id);
int al_notifier_get_generic_info(AutolangNotifier *notifier,
                                 uint32_t class_id,
                                 uint32_t *out_type1, int *out_null1,
                                 uint32_t *out_type2, int *out_null2);
size_t al_notifier_get_class_member_count(AutolangNotifier *notifier,
                                          uint32_t class_id);
int al_notifier_get_class_member_info(AutolangNotifier *notifier,
                                      uint32_t class_id, size_t index,
                                      const char **out_name,
                                      size_t *out_name_len,
                                      size_t *out_pos,
                                      uint32_t *out_type_id,
                                      int *out_nullable);

/* ---- Availability, Reflection & Semantic APIs ---- */
int al_compiler_is_available_type(AutolangCompiler *compiler, const char *name);
int al_compiler_is_available_function(AutolangCompiler *compiler,
                                      const char *name);
int al_compiler_is_available_class(AutolangCompiler *compiler,
                                   const char *name);
int al_compiler_is_available_global_variable(AutolangCompiler *compiler,
                                             const char *name);

char *al_compiler_get_libraries_json(AutolangCompiler *compiler);
char *al_compiler_get_classes_json(AutolangCompiler *compiler);
char *al_compiler_get_functions_json(AutolangCompiler *compiler);
char *al_compiler_get_diagnostics_json(AutolangCompiler *compiler);
void al_compiler_clear_diagnostics(AutolangCompiler *compiler);
char *al_compiler_check_script_json(AutolangCompiler *compiler,
                                    const char *code);
char *al_compiler_check_script_with_path_json(AutolangCompiler *compiler,
                                              const char *path,
                                              const char *code);
char *al_compiler_get_script_symbols_json(AutolangCompiler *compiler,
                                          const char *code);
char *al_compiler_get_script_symbols_with_path_json(AutolangCompiler *compiler,
                                                    const char *path,
                                                    const char *code);
char *al_compiler_type_of_json(AutolangCompiler *compiler, const char *code,
                               uint32_t line, uint32_t col);
char *al_compiler_scope_at_json(AutolangCompiler *compiler, const char *code,
                                uint32_t line, uint32_t col);

/* ---- Language Intelligence & Analysis Session APIs (0.0.37 / v0.0.4) ---- */
char *al_compiler_analyze_json(AutolangCompiler *compiler, const char *path,
                               const char *code);
char *al_compiler_analyze_project_json(AutolangCompiler *compiler,
                                       const char *entry_path,
                                       const char *files_json);
void al_compiler_dispose_analysis(AutolangCompiler *compiler);
char *al_compiler_get_type_at_position_json(AutolangCompiler *compiler,
                                            const char *file, uint32_t line,
                                            uint32_t col);
char *al_compiler_get_definition_at_position_json(AutolangCompiler *compiler,
                                                  const char *file,
                                                  uint32_t line, uint32_t col);
char *al_compiler_find_references_json(AutolangCompiler *compiler,
                                       const char *file, uint32_t line,
                                       uint32_t col, int include_declaration);
char *al_compiler_prepare_rename_json(AutolangCompiler *compiler,
                                      const char *file, uint32_t line,
                                      uint32_t col);
char *al_compiler_get_rename_edits_json(AutolangCompiler *compiler,
                                        const char *file, uint32_t line,
                                        uint32_t col, const char *new_name);
char *al_compiler_get_completions_json(AutolangCompiler *compiler,
                                       const char *file, uint32_t line,
                                       uint32_t col);
char *al_compiler_get_signature_help_json(AutolangCompiler *compiler,
                                          const char *file, uint32_t line,
                                          uint32_t col);

#ifdef __cplusplus
}
#endif

#endif /* AUTOLANG_CABI_H */
