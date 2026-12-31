#ifndef LIBS_SET_HPP
#define LIBS_SET_HPP

#include "backend/libs/collection_common.hpp"
#include "shared/AObject.hpp"
#include "shared/Type.hpp"

namespace Autolang {
class ANotifier;
namespace Libs {
namespace set {
struct AUnorderedSet {
	ClassId type;
	void *data;
};

using ObjStringHashable = collection::ObjStringHashable;
using ObjStringEqualable = collection::ObjStringEqualable;

using IntHashSet = HashSet<int64_t>;
using FloatHashSet = HashSet<double>;
using StringHashSet = HashSet<AObject *, ObjStringHashable, ObjStringEqualable>;
using ObjectHashSet = HashSet<AObject *, AObjectHashable, AObjectEqualable>;
AObject *constructor(ANotifier &notifier, ClassId classId, ClassId keyId);
AObject *constructor(NativeFuncInData);
AObject *remove(NativeFuncInData);
AObject *size(NativeFuncInData);
AObject *is_empty(NativeFuncInData);
AObject *is_null_or_empty(NativeFuncInData);
AObject *set_union(NativeFuncInData);
AObject *intersect(NativeFuncInData);
AObject *difference(NativeFuncInData);
AObject *for_each(NativeFuncInData);
AObject *to_array(NativeFuncInData);
AObject *contains(NativeFuncInData);
AObject *add(NativeFuncInData);
AObject *clear(NativeFuncInData);
AObject *to_string(NativeFuncInData);
AObject *clone(NativeFuncInData);
AObject *filter(NativeFuncInData);
AObject *map(NativeFuncInData);
AObject *first(NativeFuncInData);
AObject *first_or_null(NativeFuncInData);
AObject *any(NativeFuncInData);
AObject *any_fn(NativeFuncInData);
AObject *all_fn(NativeFuncInData);
AObject *none(NativeFuncInData);
AObject *none_fn(NativeFuncInData);
AObject *is_not_empty(NativeFuncInData);
AObject *plus_element(NativeFuncInData);
AObject *minus_element(NativeFuncInData);
AObject *subtract(NativeFuncInData);
AObject *join_to_string(NativeFuncInData);
AObject *contains_all(NativeFuncInData);
AObject *add_all(NativeFuncInData);
AObject *remove_all(NativeFuncInData);
AObject *retain_all(NativeFuncInData);
AObject *count_fn(NativeFuncInData);
AObject *sum_of(NativeFuncInData);
AObject *max_or_null(NativeFuncInData);
AObject *min_or_null(NativeFuncInData);
AObject *group_by(NativeFuncInData);
AObject *associate_by(NativeFuncInData);
AObject *sorted(NativeFuncInData);
AObject *sorted_descending(NativeFuncInData);
AObject *sum(NativeFuncInData);
AObject *average(NativeFuncInData);
AObject *filter_not(NativeFuncInData);
AObject *filter_not_null(NativeFuncInData);
AObject *max_of(NativeFuncInData);
AObject *min_of(NativeFuncInData);
std::string to_string(ANotifier &notifier, AObject *obj);
} // namespace set
} // namespace Libs
} // namespace Autolang

#endif
