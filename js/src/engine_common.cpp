#include "ultra/js/engine.hpp"
#include <cmath>
namespace ultra::js {
const char* ToString(EngineKind kind) {
  switch (kind) { case EngineKind::kQuickJS: return "quickjs"; case EngineKind::kV8: return "v8"; }
  return "unknown";
}
const char* ToString(PromiseState s) {
  switch (s) {
    case PromiseState::kPending: return "pending";
    case PromiseState::kFulfilled: return "fulfilled";
    case PromiseState::kRejected: return "rejected";
  }
  return "unknown";
}
const char* ToString(ValueType t) {
  switch (t) {
    case ValueType::kUndefined: return "undefined";
    case ValueType::kNull: return "null";
    case ValueType::kBoolean: return "boolean";
    case ValueType::kNumber: return "number";
    case ValueType::kString: return "string";
    case ValueType::kBigInt: return "bigint";
    case ValueType::kObject: return "object";
    case ValueType::kFunction: return "function";
    case ValueType::kSymbol: return "symbol";
    case ValueType::kPromise: return "promise";
    case ValueType::kError: return "error";
  }
  return "unknown";
}

namespace {
// التحقق من الخلفية غير مطلوب: كل Value صالح يحمل Impl من محرك ما؛ الافتراضات تعود للسلوك الموثق.
}  // namespace

ValueType Value::Type() const {
  if (!impl_) return ValueType::kUndefined;
  return impl_->TypeOfValue();
}
bool Value::AsBoolean() const { return impl_ ? impl_->AsBool() : false; }
double Value::AsNumber() const { return impl_ ? impl_->AsNum() : std::nan(""); }
std::string Value::AsString() const { return impl_ ? impl_->AsStr() : std::string(); }
std::string Value::TypeOf() const { return impl_ ? impl_->TypeOfStr() : std::string("undefined"); }

}  // namespace ultra::js
