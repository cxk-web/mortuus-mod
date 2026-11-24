// Minimal IL2CPP API surface resolved by name from GameAssembly.dll exports.
#pragma once
#include <windows.h>
#include <stdint.h>

typedef int32_t Il2CppTypeEnum;

struct Il2CppDomain;
struct Il2CppAssembly;
struct Il2CppImage;
struct Il2CppClass;
struct MethodInfo;
struct FieldInfo;
struct Il2CppType;
struct Il2CppObject;
struct Il2CppString;

struct Il2CppApi {
    Il2CppDomain* (*domain_get)();
    const Il2CppAssembly** (*domain_get_assemblies)(const Il2CppDomain*, size_t*);
    Il2CppAssembly* (*domain_assembly_open)(const Il2CppDomain*, const char*);
    Il2CppImage* (*assembly_get_image)(const Il2CppAssembly*);
    const char* (*image_get_name)(Il2CppImage*);
    size_t (*image_get_class_count)(Il2CppImage*);
    Il2CppClass* (*image_get_class)(Il2CppImage*, size_t);
    const char* (*class_get_name)(Il2CppClass*);
    const char* (*class_get_namespace)(Il2CppClass*);
    Il2CppClass* (*class_get_parent)(Il2CppClass*);
    Il2CppImage* (*class_get_image)(Il2CppClass*);
    int32_t (*class_get_flags)(Il2CppClass*);
    int32_t (*class_instance_size)(Il2CppClass*);
    int32_t (*class_value_size)(Il2CppClass*, uint32_t*);
    uint32_t (*class_get_type_token)(Il2CppClass*);
    void* (*class_get_static_field_data)(Il2CppClass*);
    FieldInfo* (*class_get_fields)(Il2CppClass*, void**);
    const MethodInfo* (*class_get_methods)(Il2CppClass*, void**);
    FieldInfo* (*class_get_field_from_name)(Il2CppClass*, const char*);
    const MethodInfo* (*class_get_method_from_name)(Il2CppClass*, const char*, int);
    bool (*class_is_valuetype)(Il2CppClass*);
    bool (*class_is_enum)(Il2CppClass*);
    bool (*class_is_interface)(Il2CppClass*);
    bool (*class_is_abstract)(Il2CppClass*);
    bool (*class_is_generic)(Il2CppClass*);
    Il2CppClass* (*class_from_name)(const Il2CppImage*, const char*, const char*);
    Il2CppClass* (*object_get_class)(Il2CppObject*);
    size_t (*field_get_offset)(FieldInfo*);
    const char* (*field_get_name)(FieldInfo*);
    Il2CppType* (*field_get_type)(FieldInfo*);
    int32_t (*field_get_flags)(FieldInfo*);
    bool (*field_is_literal)(FieldInfo*);
    const char* (*method_get_name)(const MethodInfo*);
    int32_t (*method_get_param_count)(const MethodInfo*);
    const char* (*method_get_param_name)(const MethodInfo*, int);
    const Il2CppType* (*method_get_param)(const MethodInfo*, int);
    const Il2CppType* (*method_get_return_type)(const MethodInfo*);
    uint32_t (*method_get_token)(const MethodInfo*);
    uint32_t (*method_get_flags)(const MethodInfo*, uint32_t*);
    bool (*method_is_instance)(const MethodInfo*);
    bool (*method_is_generic)(const MethodInfo*);

    const char* (*type_get_name)(const Il2CppType*);
    int32_t (*type_get_type)(const Il2CppType*);
    Il2CppClass* (*class_from_il2cpp_type)(const Il2CppType*);
    void* (*thread_attach)(Il2CppDomain*);
    Il2CppObject* (*object_new)(Il2CppClass*);
    void (*runtime_class_init)(Il2CppClass*);
    Il2CppObject* (*runtime_invoke)(const MethodInfo*, void*, void**, Il2CppObject**);
    Il2CppString* (*string_new)(const char*);
    int32_t (*string_length)(Il2CppString*);
    uint16_t* (*string_chars)(Il2CppString*);
    void (*gc_foreach_heap)(void (*)(Il2CppObject*, void*), void*);
    void (*field_static_get_value)(FieldInfo*, void*);
    void (*field_static_set_value)(FieldInfo*, void*);
    int32_t (*array_length)(Il2CppObject*);
    void (*field_get_value)(Il2CppObject*, FieldInfo*, void*);
    void (*field_set_value)(Il2CppObject*, FieldInfo*, void*);
    Il2CppType* (*class_get_type)(Il2CppClass*);
    Il2CppObject* (*type_get_object)(const Il2CppType*);
};

extern Il2CppApi g_api;
bool Il2CppBind();

