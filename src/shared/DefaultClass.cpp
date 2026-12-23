#ifndef DEFAULT_CLASS_CPP
#define DEFAULT_CLASS_CPP

#include "frontend/parser/Debugger.hpp"
#include "shared/DefaultClass.hpp"
#include "shared/DefaultFunction.hpp"
#include "frontend/ACompiler.hpp"

namespace Autolang {
namespace DefaultClass {

AObject* nullObject = nullptr;
AObject* trueObject = nullptr;
AObject* falseObject = nullptr;

void init(ACompiler& compiler) {
	static AObject constObjects[builtInObjectSize] = {
		AObject(nullClassId), AObject(boolClassId), AObject(boolClassId)
	};
	// Chỉ gán một lần: luồng khác có thể đang đọc các con trỏ này
	static const bool initialized = [] {
		nullObject  = &constObjects[0];
		trueObject  = &constObjects[1];
		falseObject = &constObjects[2];
		trueObject->b = true;
		falseObject->b = false;
		for (AObject &constant : constObjects) constant.refCount = refCountForGlobal;
		return true;
	}();
	(void)initialized;

	// Chỉ ghi khi chương trình đã chạy làm lệch: luồng khác có thể đang đọc cùng hằng này
	for (AObject *constant : {nullObject, trueObject, falseObject}) {
		if (constant->refCount != refCountForGlobal) constant->refCount = refCountForGlobal;
	}
}

}
}

#endif