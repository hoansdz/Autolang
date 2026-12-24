package autolang

/*
#include <stdlib.h>
#include "autolang_cabi.h"
*/
import "C"

import (
	"encoding/json"
	"fmt"
	"math"
	"reflect"
	"runtime/cgo"
	"strings"
	"unsafe"
)

func aobjectToGo(n *C.AutolangNotifier, obj *C.AutolangObject) (any, error) {
	if obj == nil {
		return nil, nil
	}
	kind := C.al_obj_get_kind(n, obj)
	switch kind {
	case C.AL_KIND_NULL, C.AL_KIND_VOID:
		return nil, nil
	case C.AL_KIND_INT:
		return int64(C.al_obj_as_int(obj)), nil
	case C.AL_KIND_FLOAT:
		return float64(C.al_obj_as_float(obj)), nil
	case C.AL_KIND_BOOL:
		return C.al_obj_as_bool(obj) != 0, nil
	case C.AL_KIND_CHAR:
		return rune(C.al_obj_as_char(obj)), nil
	case C.AL_KIND_STRING:
		var length C.size_t
		ptr := C.al_obj_as_string(obj, &length)
		if length == 0 || ptr == nil {
			return "", nil
		}
		return C.GoStringN(ptr, C.int(length)), nil
	case C.AL_KIND_BYTES:
		var length C.size_t
		ptr := C.al_obj_as_bytes(obj, &length)
		if length == 0 || ptr == nil {
			return []byte{}, nil
		}
		return C.GoBytes(unsafe.Pointer(ptr), C.int(length)), nil
	case C.AL_KIND_JSON:
		var length C.size_t
		cStr := C.al_obj_as_json_string(obj, &length)
		if cStr == nil {
			return nil, nil
		}
		defer C.al_string_free(cStr)
		raw := C.GoStringN(cStr, C.int(length))
		var out any
		if err := json.Unmarshal([]byte(raw), &out); err != nil {
			return nil, err
		}
		return out, nil
	case C.AL_KIND_HOST_OBJECT:
		h := C.al_obj_as_host_handle(obj)
		if h == 0 {
			return nil, nil
		}
		return cgo.Handle(h).Value(), nil
	case C.AL_KIND_ARRAY:
		count := int(C.al_obj_array_len(obj))
		out := make([]any, count)
		storage := C.al_obj_array_storage_kind(obj)
		switch storage {
		case C.AL_KIND_INT:
			for i := 0; i < count; i++ {
				out[i] = int64(C.al_obj_array_get_int(obj, C.size_t(i)))
			}
		case C.AL_KIND_FLOAT:
			for i := 0; i < count; i++ {
				out[i] = float64(C.al_obj_array_get_float(obj, C.size_t(i)))
			}
		default:
			for i := 0; i < count; i++ {
				v, err := aobjectToGo(n, C.al_obj_array_get_obj(obj, C.size_t(i)))
				if err != nil {
					return nil, err
				}
				out[i] = v
			}
		}
		return out, nil
	case C.AL_KIND_SET:
		var items **C.AutolangObject
		var count C.size_t
		var needsRelease C.int
		if C.al_obj_set_copy_items(n, obj, &items, &count, &needsRelease) == 0 {
			return nil, fmt.Errorf("failed to copy AutoLang Set items")
		}
		defer C.al_obj_free_temp_list(n, items, count, needsRelease)
		out := make([]any, int(count))
		if count > 0 && items != nil {
			slice := unsafe.Slice(items, int(count))
			for i, item := range slice {
				v, err := aobjectToGo(n, item)
				if err != nil {
					return nil, err
				}
				out[i] = v
			}
		}
		return out, nil
	case C.AL_KIND_MAP:
		var keys **C.AutolangObject
		var vals **C.AutolangObject
		var count C.size_t
		var keysNeedRelease C.int
		if C.al_obj_map_copy_entries(n, obj, &keys, &vals, &count, &keysNeedRelease) == 0 {
			return nil, fmt.Errorf("failed to copy AutoLang Map entries")
		}
		defer C.al_obj_free_temp_list(n, keys, count, keysNeedRelease)
		defer C.al_obj_free_temp_list(n, vals, count, 0)
		out := make(map[any]any, int(count))
		if count > 0 && keys != nil && vals != nil {
			kSlice := unsafe.Slice(keys, int(count))
			vSlice := unsafe.Slice(vals, int(count))
			for i := 0; i < int(count); i++ {
				k, err := aobjectToGo(n, kSlice[i])
				if err != nil {
					return nil, err
				}
				v, err := aobjectToGo(n, vSlice[i])
				if err != nil {
					return nil, err
				}
				out[k] = v
			}
		}
		return out, nil
	case C.AL_KIND_CLASS_OBJECT:
		count := int(C.al_obj_member_count(n, obj))
		out := make(map[string]any, count)
		for i := 0; i < count; i++ {
			var cName *C.char
			var cNameLen C.size_t
			var cVal *C.AutolangObject
			if C.al_obj_member_get_at(n, obj, C.size_t(i), &cName, &cNameLen, &cVal) == 0 {
				continue
			}
			v, err := aobjectToGo(n, cVal)
			if err != nil {
				return nil, err
			}
			out[C.GoStringN(cName, C.int(cNameLen))] = v
		}
		return out, nil
	case C.AL_KIND_FUNCTION:
		return holdFunction(n, obj)
	default:
		return nil, fmt.Errorf("unsupported AutoLang value kind: %d", int(kind))
	}
}

func convertGoArgToParam(val any, targetType reflect.Type) (reflect.Value, error) {
	if targetType.Kind() == reflect.Interface {
		if val == nil {
			return reflect.Zero(targetType), nil
		}
		rv := reflect.ValueOf(val)
		if rv.Type().Implements(targetType) {
			return rv, nil
		}
		return reflect.Value{}, fmt.Errorf("value of type %s does not implement %s", rv.Type(), targetType)
	}

	if val == nil {
		switch targetType.Kind() {
		case reflect.Ptr, reflect.Slice, reflect.Map, reflect.Func, reflect.Chan:
			return reflect.Zero(targetType), nil
		default:
			return reflect.Value{}, fmt.Errorf("cannot pass nil to non-nillable parameter type %s", targetType)
		}
	}

	rv := reflect.ValueOf(val)
	if rv.Type().AssignableTo(targetType) {
		return rv, nil
	}

	switch targetType.Kind() {
	case reflect.Int, reflect.Int8, reflect.Int16, reflect.Int32, reflect.Int64:
		switch v := val.(type) {
		case int64:
			return reflect.ValueOf(v).Convert(targetType), nil
		case int:
			return reflect.ValueOf(v).Convert(targetType), nil
		case float64:
			if math.Trunc(v) != v {
				return reflect.Value{}, fmt.Errorf("expected integer, got float %v", v)
			}
			return reflect.ValueOf(int64(v)).Convert(targetType), nil
		case rune:
			return reflect.ValueOf(int64(v)).Convert(targetType), nil
		}
	case reflect.Uint, reflect.Uint8, reflect.Uint16, reflect.Uint32, reflect.Uint64, reflect.Uintptr:
		switch v := val.(type) {
		case int64:
			if v < 0 {
				return reflect.Value{}, fmt.Errorf("negative integer %d cannot convert to %s", v, targetType)
			}
			return reflect.ValueOf(uint64(v)).Convert(targetType), nil
		case float64:
			if v < 0 || math.Trunc(v) != v {
				return reflect.Value{}, fmt.Errorf("expected non-negative integer, got %v", v)
			}
			return reflect.ValueOf(uint64(v)).Convert(targetType), nil
		}
	case reflect.Float32, reflect.Float64:
		switch v := val.(type) {
		case float64:
			return reflect.ValueOf(v).Convert(targetType), nil
		case int64:
			return reflect.ValueOf(float64(v)).Convert(targetType), nil
		}
	case reflect.Bool:
		if b, ok := val.(bool); ok {
			return reflect.ValueOf(b).Convert(targetType), nil
		}
	case reflect.String:
		if s, ok := val.(string); ok {
			return reflect.ValueOf(s).Convert(targetType), nil
		}
	case reflect.Slice:
		if targetType.Elem().Kind() == reflect.Uint8 {
			if bs, ok := val.([]byte); ok {
				return reflect.ValueOf(bs).Convert(targetType), nil
			}
		}
		if srcSlice, ok := val.([]any); ok {
			out := reflect.MakeSlice(targetType, len(srcSlice), len(srcSlice))
			for i, item := range srcSlice {
				elemVal, err := convertGoArgToParam(item, targetType.Elem())
				if err != nil {
					return reflect.Value{}, fmt.Errorf("slice element %d: %w", i, err)
				}
				out.Index(i).Set(elemVal)
			}
			return out, nil
		}
	case reflect.Map:
		if srcMap, ok := val.(map[any]any); ok {
			out := reflect.MakeMapWithSize(targetType, len(srcMap))
			for k, v := range srcMap {
				kVal, err := convertGoArgToParam(k, targetType.Key())
				if err != nil {
					return reflect.Value{}, fmt.Errorf("map key: %w", err)
				}
				vVal, err := convertGoArgToParam(v, targetType.Elem())
				if err != nil {
					return reflect.Value{}, fmt.Errorf("map value: %w", err)
				}
				out.SetMapIndex(kVal, vVal)
			}
			return out, nil
		}
		if srcMap, ok := val.(map[string]any); ok {
			out := reflect.MakeMapWithSize(targetType, len(srcMap))
			for k, v := range srcMap {
				kVal, err := convertGoArgToParam(k, targetType.Key())
				if err != nil {
					return reflect.Value{}, fmt.Errorf("map key: %w", err)
				}
				vVal, err := convertGoArgToParam(v, targetType.Elem())
				if err != nil {
					return reflect.Value{}, fmt.Errorf("map value: %w", err)
				}
				out.SetMapIndex(kVal, vVal)
			}
			return out, nil
		}
	case reflect.Struct:
		if m, ok := val.(map[string]any); ok {
			return mapToStruct(m, targetType)
		}
	case reflect.Ptr:
		if targetType.Elem().Kind() == reflect.Struct {
			if m, ok := val.(map[string]any); ok {
				s, err := mapToStruct(m, targetType.Elem())
				if err != nil {
					return reflect.Value{}, err
				}
				ptr := reflect.New(targetType.Elem())
				ptr.Elem().Set(s)
				return ptr, nil
			}
		}
	}

	if rv.Type().ConvertibleTo(targetType) {
		return rv.Convert(targetType), nil
	}
	return reflect.Value{}, fmt.Errorf("cannot convert %T to %s", val, targetType)
}

func fieldTagName(f reflect.StructField) string {
	if tag := f.Tag.Get("autolang"); tag != "" && tag != "-" {
		return strings.Split(tag, ",")[0]
	}
	if tag := f.Tag.Get("json"); tag != "" && tag != "-" {
		name := strings.Split(tag, ",")[0]
		if name != "" {
			return name
		}
	}
	return f.Name
}

func lookupMapField(m map[string]any, field reflect.StructField) (any, bool) {
	tag := fieldTagName(field)
	if v, ok := m[tag]; ok {
		return v, true
	}
	if v, ok := m[field.Name]; ok {
		return v, true
	}
	for k, v := range m {
		if strings.EqualFold(k, tag) || strings.EqualFold(k, field.Name) {
			return v, true
		}
	}
	return nil, false
}

func mapToStruct(m map[string]any, targetType reflect.Type) (reflect.Value, error) {
	out := reflect.New(targetType).Elem()
	for i := 0; i < targetType.NumField(); i++ {
		f := targetType.Field(i)
		if !f.IsExported() {
			continue
		}
		raw, ok := lookupMapField(m, f)
		if !ok {
			continue
		}
		val, err := convertGoArgToParam(raw, f.Type)
		if err != nil {
			return reflect.Value{}, fmt.Errorf("field %s: %w", f.Name, err)
		}
		out.Field(i).Set(val)
	}
	return out, nil
}

func structToMap(val reflect.Value) map[string]any {
	t := val.Type()
	m := make(map[string]any, t.NumField())
	for i := 0; i < t.NumField(); i++ {
		f := t.Field(i)
		if !f.IsExported() {
			continue
		}
		m[fieldTagName(f)] = val.Field(i).Interface()
	}
	return m
}

func lookupStructField(val reflect.Value, memberName string) (any, bool) {
	t := val.Type()
	for i := 0; i < t.NumField(); i++ {
		f := t.Field(i)
		if !f.IsExported() {
			continue
		}
		if fieldTagName(f) == memberName || f.Name == memberName {
			return val.Field(i).Interface(), true
		}
	}
	for i := 0; i < t.NumField(); i++ {
		f := t.Field(i)
		if !f.IsExported() {
			continue
		}
		if strings.EqualFold(fieldTagName(f), memberName) || strings.EqualFold(f.Name, memberName) {
			return val.Field(i).Interface(), true
		}
	}
	return nil, false
}

func isNilInterfaceOrPtr(v any) bool {
	if v == nil {
		return true
	}
	rv := reflect.ValueOf(v)
	switch rv.Kind() {
	case reflect.Ptr, reflect.Interface, reflect.Slice, reflect.Map, reflect.Func, reflect.Chan:
		return rv.IsNil()
	default:
		return false
	}
}

func goValueToAObject(n *C.AutolangNotifier, val any, targetClassID C.uint32_t, nullable bool) *C.AutolangObject {
	kind := C.al_notifier_get_class_kind(n, targetClassID)

	if kind == C.AL_KIND_VOID {
		if val != nil {
			throwNotifierException(n, "Void function should not return a value")
		}
		return nil
	}

	if isNilInterfaceOrPtr(val) {
		if nullable || kind == C.AL_KIND_NULL {
			return C.al_notifier_create_null(n)
		}
		throwNotifierException(n, fmt.Sprintf("Expected non-null value for type '%s'", takeCString(C.al_notifier_get_class_name(n, targetClassID))))
		return nil
	}

	if _, ok := val.(*Function); ok && kind != C.AL_KIND_HOST_OBJECT {
		throwNotifierException(n, "Passing a function into AutoLang is not supported")
		return nil
	}

	// Unwrap non-nil pointers (e.g. *string, *int64) for non-HostObject targets.
	if kind != C.AL_KIND_HOST_OBJECT {
		for {
			rv := reflect.ValueOf(val)
			if rv.Kind() != reflect.Ptr || rv.IsNil() {
				break
			}
			val = rv.Elem().Interface()
		}
	}

	switch kind {
	case C.AL_KIND_INT:
		if v, ok := toInt64(val); ok {
			return C.al_notifier_create_int(n, C.int64_t(v))
		}
		throwNotifierException(n, fmt.Sprintf("Expected Int, got %T", val))
		return nil

	case C.AL_KIND_FLOAT:
		if v, ok := toFloat64(val); ok {
			return C.al_notifier_create_float(n, C.double(v))
		}
		throwNotifierException(n, fmt.Sprintf("Expected Float, got %T", val))
		return nil

	case C.AL_KIND_BOOL:
		if b, ok := val.(bool); ok {
			if b {
				return C.al_notifier_create_bool(n, 1)
			}
			return C.al_notifier_create_bool(n, 0)
		}
		throwNotifierException(n, fmt.Sprintf("Expected Bool, got %T", val))
		return nil

	case C.AL_KIND_CHAR:
		switch v := val.(type) {
		case rune:
			return C.al_notifier_create_char(n, C.uint32_t(v))
		case int64:
			return C.al_notifier_create_char(n, C.uint32_t(v))
		default:
			throwNotifierException(n, fmt.Sprintf("Expected Char/rune, got %T", val))
			return nil
		}

	case C.AL_KIND_STRING:
		if s, ok := val.(string); ok {
			cStr := C.CString(s)
			defer C.free(unsafe.Pointer(cStr))
			return C.al_notifier_create_string(n, cStr, C.size_t(len(s)))
		}
		throwNotifierException(n, fmt.Sprintf("Expected String, got %T", val))
		return nil

	case C.AL_KIND_BYTES:
		if bs, ok := val.([]byte); ok {
			if len(bs) == 0 {
				return C.al_notifier_create_bytes(n, nil, 0)
			}
			return C.al_notifier_create_bytes(n, (*C.uint8_t)(unsafe.Pointer(&bs[0])), C.size_t(len(bs)))
		}
		throwNotifierException(n, fmt.Sprintf("Expected []byte, got %T", val))
		return nil

	case C.AL_KIND_JSON:
		raw, err := json.Marshal(val)
		if err != nil {
			throwNotifierException(n, fmt.Sprintf("Cannot marshal Go value to JSON: %v", err))
			return nil
		}
		cStr := C.CString(string(raw))
		defer C.free(unsafe.Pointer(cStr))
		return C.al_notifier_create_json_from_string(n, cStr, C.size_t(len(raw)))

	case C.AL_KIND_HOST_OBJECT:
		h := newHostHandle(val)
		return C.al_notifier_create_host_object(n, targetClassID, h)

	case C.AL_KIND_ARRAY:
		var elemType C.uint32_t
		var elemNull C.int
		C.al_notifier_get_generic_info(n, targetClassID, &elemType, &elemNull, nil, nil)
		rv := reflect.ValueOf(val)
		if rv.Kind() != reflect.Slice && rv.Kind() != reflect.Array {
			throwNotifierException(n, fmt.Sprintf("Expected slice/array for AutoLang Array, got %T", val))
			return nil
		}
		arr := C.al_notifier_create_array(n, targetClassID, elemType, elemNull)
		for i := 0; i < rv.Len(); i++ {
			elem := goValueToAObject(n, rv.Index(i).Interface(), elemType, elemNull != 0)
			if C.al_notifier_has_exception(n) != 0 {
				C.al_notifier_release(n, arr)
				return nil
			}
			C.al_notifier_array_add(n, arr, elem)
		}
		return arr

	case C.AL_KIND_SET:
		var elemType C.uint32_t
		var elemNull C.int
		C.al_notifier_get_generic_info(n, targetClassID, &elemType, &elemNull, nil, nil)
		setObj := C.al_notifier_create_set(n, targetClassID, elemType, elemNull)
		rv := reflect.ValueOf(val)
		switch rv.Kind() {
		case reflect.Slice, reflect.Array:
			for i := 0; i < rv.Len(); i++ {
				elem := goValueToAObject(n, rv.Index(i).Interface(), elemType, elemNull != 0)
				if C.al_notifier_has_exception(n) != 0 {
					C.al_notifier_release(n, setObj)
					return nil
				}
				C.al_notifier_set_add(n, setObj, elem, elemType, elemNull)
			}
			return setObj
		case reflect.Map:
			iter := rv.MapRange()
			for iter.Next() {
				elem := goValueToAObject(n, iter.Key().Interface(), elemType, elemNull != 0)
				if C.al_notifier_has_exception(n) != 0 {
					C.al_notifier_release(n, setObj)
					return nil
				}
				C.al_notifier_set_add(n, setObj, elem, elemType, elemNull)
			}
			return setObj
		default:
			C.al_notifier_release(n, setObj)
			throwNotifierException(n, fmt.Sprintf("Expected slice or map-set for AutoLang Set, got %T", val))
			return nil
		}

	case C.AL_KIND_MAP:
		var keyType, valType C.uint32_t
		var keyNull, valNull C.int
		C.al_notifier_get_generic_info(n, targetClassID, &keyType, &keyNull, &valType, &valNull)
		rv := reflect.ValueOf(val)
		if rv.Kind() != reflect.Map {
			throwNotifierException(n, fmt.Sprintf("Expected map for AutoLang Map, got %T", val))
			return nil
		}
		mapObj := C.al_notifier_create_map(n, targetClassID, keyType, keyNull)
		iter := rv.MapRange()
		for iter.Next() {
			kObj := goValueToAObject(n, iter.Key().Interface(), keyType, keyNull != 0)
			if C.al_notifier_has_exception(n) != 0 {
				C.al_notifier_release(n, mapObj)
				return nil
			}
			vObj := goValueToAObject(n, iter.Value().Interface(), valType, valNull != 0)
			if C.al_notifier_has_exception(n) != 0 {
				C.al_notifier_release(n, kObj)
				C.al_notifier_release(n, mapObj)
				return nil
			}
			C.al_notifier_map_put(n, mapObj, kObj, vObj, keyType, keyNull)
		}
		return mapObj

	case C.AL_KIND_CLASS_OBJECT:
		rv := reflect.ValueOf(val)
		if rv.Kind() == reflect.Ptr {
			rv = rv.Elem()
		}
		isStruct := rv.Kind() == reflect.Struct
		var srcMap map[string]any
		if !isStruct {
			if m, ok := val.(map[string]any); ok {
				srcMap = m
			} else {
				throwNotifierException(n, fmt.Sprintf("Expected struct or map[string]any for class '%s', got %T", takeCString(C.al_notifier_get_class_name(n, targetClassID)), val))
				return nil
			}
		}
		obj := C.al_notifier_create_class_object(n, targetClassID)
		memberCount := int(C.al_notifier_get_class_member_count(n, targetClassID))
		for i := 0; i < memberCount; i++ {
			var cName *C.char
			var cNameLen C.size_t
			var pos C.size_t
			var memberType C.uint32_t
			var memberNull C.int
			if C.al_notifier_get_class_member_info(n, targetClassID, C.size_t(i), &cName, &cNameLen, &pos, &memberType, &memberNull) == 0 {
				continue
			}
			name := C.GoStringN(cName, C.int(cNameLen))
			var raw any
			var found bool
			if isStruct {
				raw, found = lookupStructField(rv, name)
			} else {
				raw, found = srcMap[name]
			}
			if !found || isNilInterfaceOrPtr(raw) {
				if memberNull != 0 {
					C.al_notifier_class_object_set_member(obj, pos, C.al_notifier_create_null(n))
					continue
				}
				C.al_notifier_release(n, obj)
				throwNotifierException(n, fmt.Sprintf("Missing required non-nullable field '%s'", name))
				return nil
			}
			fieldObj := goValueToAObject(n, raw, memberType, memberNull != 0)
			if C.al_notifier_has_exception(n) != 0 || fieldObj == nil {
				C.al_notifier_release(n, obj)
				return nil
			}
			C.al_notifier_class_object_set_member(obj, pos, fieldObj)
		}
		return obj

	case C.AL_KIND_NULL:
		throwNotifierException(n, fmt.Sprintf("Expected null, got %T", val))
		return nil

	default:
		throwNotifierException(n, fmt.Sprintf("Unsupported conversion from Go %T to AutoLang '%s'", val, takeCString(C.al_notifier_get_class_name(n, targetClassID))))
		return nil
	}
}

func toInt64(val any) (int64, bool) {
	switch v := val.(type) {
	case int:
		return int64(v), true
	case int8:
		return int64(v), true
	case int16:
		return int64(v), true
	case int32:
		return int64(v), true
	case int64:
		return v, true
	case uint:
		return int64(v), true
	case uint8:
		return int64(v), true
	case uint16:
		return int64(v), true
	case uint32:
		return int64(v), true
	case uint64:
		return int64(v), true
	default:
		return 0, false
	}
}

func toFloat64(val any) (float64, bool) {
	if i, ok := toInt64(val); ok {
		return float64(i), true
	}
	switch v := val.(type) {
	case float32:
		return float64(v), true
	case float64:
		return v, true
	default:
		return 0, false
	}
}
