#pragma once

#include <QObject>

#include <memory>

namespace kannu::test {

// A property as a view shows it: read once, then again only when its model says that it changed.
template <typename Model, typename Value>
std::shared_ptr<const Value> shown(Model& model, Value (Model::*read)() const,
                                   void (Model::*changed)()) {
    auto value = std::make_shared<Value>((model.*read)());
    QObject::connect(&model, changed, &model,
                     [&model, read, value] { *value = (model.*read)(); });
    return value;
}

}  // namespace kannu::test
