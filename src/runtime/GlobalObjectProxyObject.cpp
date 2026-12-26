/*
 * Copyright (c) 2020-present Samsung Electronics Co., Ltd
 *
 *  This library is free software; you can redistribute it and/or
 *  modify it under the terms of the GNU Lesser General Public
 *  License as published by the Free Software Foundation; either
 *  version 2.1 of the License, or (at your option) any later version.
 *
 *  This library is distributed in the hope that it will be useful,
 *  but WITHOUT ANY WARRANTY; without even the implied warranty of
 *  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 *  Lesser General Public License for more details.
 *
 *  You should have received a copy of the GNU Lesser General Public
 *  License along with this library; if not, write to the Free Software
 *  Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA  02110-1301
 *  USA
 */

#include "Escargot.h"
#include "GlobalObjectProxyObject.h"
#include "heap/Heap.h"
#include "api/internal/ValueAdapter.h"

namespace Escargot {

void* GlobalObjectProxyObject::operator new(size_t size)
{
#if defined(ESCARGOT_USE_32BIT_IN_64BIT)
    if (UNLIKELY(!Heap::isCompressedTypeInitialized(Heap::CompressedType::GlobalObjectProxyObject))) {
        GC_word bitmap[(sizeof(GlobalObjectProxyObject) / 4 + GC_WORDSZ - 1) / GC_WORDSZ] = { 0 };
        Object::fillCompressedGCDescriptor(bitmap);
        GC_set_bit(bitmap, offsetof(GlobalObjectProxyObject, m_target) / 4);
        Heap::initializeCompressedType(Heap::CompressedType::GlobalObjectProxyObject, size, bitmap, sizeof(GlobalObjectProxyObject) / 4);
    }
    return Heap::mallocCompressed(Heap::CompressedType::GlobalObjectProxyObject, size);
#else
    return GC_MALLOC(size);
#endif
}

Optional<GlobalObjectProxyObject*> GlobalObjectProxyObject::checkPropertyRead(ExecutionState& state, const ObjectPropertyName& property)
{
    if (!property.isUIntType() && property.objectStructurePropertyName().hasAtomicString()) {
        return checkSecurity(state, GlobalObjectProxyObjectRef::Read, property.objectStructurePropertyName().asAtomicString());
    }
    return checkSecurity(state, property.isUIntType() ? GlobalObjectProxyObjectRef::ReadIndex : GlobalObjectProxyObjectRef::Read, Optional<AtomicString>());
}

Optional<Object*> GlobalObjectProxyObject::crossOriginProperties(ExecutionState& state)
{
    if (m_accessControl != AccessControl::CrossOriginHandler) {
        return nullptr;
    }
    auto exposed = m_crossOriginHandler->exposedProperties(toRef(&state), toRef(this));
    return exposed ? toImpl(exposed.value()) : nullptr;
}

void GlobalObjectProxyObject::denyCrossOriginAccess(ExecutionState& state)
{
    m_crossOriginHandler->denyAccess(toRef(&state));
    // continuing would report an operation which did not happen
    RELEASE_ASSERT_NOT_REACHED();
}

// https://html.spec.whatwg.org/multipage/nav-history-apis.html#crossorigingetownpropertyhelper-(-o,-p-)
ObjectGetResult GlobalObjectProxyObject::crossOriginGetOwnProperty(ExecutionState& state, Object* exposed, const ObjectPropertyName& P)
{
    ObjectGetResult desc = exposed->getOwnProperty(state, P);
    if (desc.hasValue()) {
        return desc;
    }
    uint32_t index = P.tryToUseAsIndexProperty();
    bool isIndex = index != Value::InvalidIndexPropertyValue;
    Value key = isIndex ? Value(index) : P.toPlainValue();
    auto value = m_crossOriginHandler->missingProperty(toRef(&state), toRef(this), toRef(exposed), toRef(key));
    if (value) {
        // the child window at an index is the only enumerable property
        return ObjectGetResult(toImpl(value.value()), false, isIndex, true);
    }
    desc = exposed->getOwnProperty(state, P);
    if (!desc.hasValue()) {
        denyCrossOriginAccess(state);
    }
    return desc;
}

ObjectGetResult GlobalObjectProxyObject::get(ExecutionState& state, const ObjectPropertyName& P, const Value& receiver)
{
    if (auto exposed = crossOriginProperties(state)) {
        ObjectGetResult desc = crossOriginGetOwnProperty(state, exposed.value(), P);
        if (!desc.isDataProperty() && (!desc.jsGetterSetter()->hasGetter() || desc.jsGetterSetter()->getter().isUndefined())) {
            denyCrossOriginAccess(state);
        }
        return desc;
    }
    if (auto child = checkPropertyRead(state, P)) {
        return ObjectGetResult(Value(child.value()), false, false, true);
    }
    return m_target->get(state, P, receiver);
}

bool GlobalObjectProxyObject::set(ExecutionState& state, const ObjectPropertyName& P, const Value& v, const Value& receiver)
{
    if (auto exposed = crossOriginProperties(state)) {
        ObjectGetResult desc = crossOriginGetOwnProperty(state, exposed.value(), P);
        if (desc.isDataProperty() || !desc.jsGetterSetter()->hasSetter() || desc.jsGetterSetter()->setter().isUndefined()) {
            denyCrossOriginAccess(state);
        }
        Value argument = v;
        Object::call(state, desc.jsGetterSetter()->setter(), receiver, 1, &argument);
        return true;
    }
    if (!P.isUIntType() && P.objectStructurePropertyName().hasAtomicString()) {
        checkSecurity(state, GlobalObjectProxyObjectRef::AccessOperationType::Write, P.objectStructurePropertyName().asAtomicString());
    } else {
        checkSecurity(state, GlobalObjectProxyObjectRef::AccessOperationType::Write, Optional<AtomicString>());
    }
    return m_target->Object::set(state, P, v, receiver);
}

ObjectHasPropertyResult GlobalObjectProxyObject::hasProperty(ExecutionState& state, const ObjectPropertyName& P)
{
    if (auto exposed = crossOriginProperties(state)) {
        return crossOriginGetOwnProperty(state, exposed.value(), P);
    }
    if (auto child = checkPropertyRead(state, P)) {
        return ObjectGetResult(Value(child.value()), false, false, true);
    }
    return m_target->hasProperty(state, P);
}

ObjectGetResult GlobalObjectProxyObject::getOwnProperty(ExecutionState& state, const ObjectPropertyName& P)
{
    if (auto exposed = crossOriginProperties(state)) {
        return crossOriginGetOwnProperty(state, exposed.value(), P);
    }
    if (auto child = checkPropertyRead(state, P)) {
        return ObjectGetResult(Value(child.value()), false, false, true);
    }
    return m_target->getOwnProperty(state, P);
}

bool GlobalObjectProxyObject::defineOwnProperty(ExecutionState& state, const ObjectPropertyName& P, const ObjectPropertyDescriptor& desc)
{
    if (crossOriginProperties(state)) {
        denyCrossOriginAccess(state);
    }
    if (!P.isUIntType() && P.objectStructurePropertyName().hasAtomicString()) {
        checkSecurity(state, GlobalObjectProxyObjectRef::AccessOperationType::Write, P.objectStructurePropertyName().asAtomicString());
    } else {
        checkSecurity(state, GlobalObjectProxyObjectRef::AccessOperationType::Write, Optional<AtomicString>());
    }
    return m_target->defineOwnProperty(state, P, desc);
}

bool GlobalObjectProxyObject::deleteOwnProperty(ExecutionState& state, const ObjectPropertyName& P)
{
    if (crossOriginProperties(state)) {
        denyCrossOriginAccess(state);
    }
    if (!P.isUIntType() && P.objectStructurePropertyName().hasAtomicString()) {
        checkSecurity(state, GlobalObjectProxyObjectRef::AccessOperationType::Write, P.objectStructurePropertyName().asAtomicString());
    } else {
        checkSecurity(state, GlobalObjectProxyObjectRef::AccessOperationType::Write, Optional<AtomicString>());
    }
    return m_target->deleteOwnProperty(state, P);
}

Value GlobalObjectProxyObject::getPrototype(ExecutionState& state)
{
    if (crossOriginProperties(state)) {
        return Value(Value::Null);
    }
    checkSecurity(state, GlobalObjectProxyObjectRef::AccessOperationType::Read, Optional<AtomicString>());
    return m_target->getPrototype(state);
}

Object* GlobalObjectProxyObject::getPrototypeObject(ExecutionState& state)
{
    if (crossOriginProperties(state)) {
        return nullptr;
    }
    checkSecurity(state, GlobalObjectProxyObjectRef::AccessOperationType::Read, Optional<AtomicString>());
    return m_target->getPrototypeObject(state);
}

bool GlobalObjectProxyObject::setPrototype(ExecutionState& state, const Value& proto)
{
    if (crossOriginProperties(state)) {
        return proto.isNull();
    }
    checkSecurity(state, GlobalObjectProxyObjectRef::AccessOperationType::Write, Optional<AtomicString>());
    return m_target->setPrototype(state, proto);
}

Object::OwnPropertyKeyVector GlobalObjectProxyObject::ownPropertyKeys(ExecutionState& state)
{
    if (crossOriginProperties(state)) {
        auto* keys = m_crossOriginHandler->ownPropertyKeys(toRef(&state), toRef(this));
        OwnPropertyKeyVector result;
        for (size_t i = 0; i < keys->size(); i++) {
            result.pushBack(toImpl(keys->at(i)));
        }
        return result;
    }
    checkSecurity(state, GlobalObjectProxyObjectRef::AccessOperationType::Read, Optional<AtomicString>());
    return m_target->ownPropertyKeys(state);
}

void GlobalObjectProxyObject::enumeration(ExecutionState& state, bool (*callback)(ExecutionState& state, Object* self, const ObjectPropertyName&, const ObjectStructurePropertyDescriptor& desc, void* data), void* data, bool shouldSkipSymbolKey)
{
    if (crossOriginProperties(state)) {
        for (const Value& key : ownPropertyKeys(state)) {
            if (shouldSkipSymbolKey && key.isSymbol()) {
                continue;
            }
            ObjectPropertyName name(state, key);
            ObjectGetResult result = getOwnProperty(state, name);
            int attribute = ObjectStructurePropertyDescriptor::ConfigurablePresent | (result.isEnumerable() ? ObjectStructurePropertyDescriptor::EnumerablePresent : 0);
            auto desc = ObjectStructurePropertyDescriptor::createDataDescriptor(static_cast<ObjectStructurePropertyDescriptor::PresentAttribute>(attribute));
            if (!callback(state, this, name, desc, data)) {
                break;
            }
        }
        return;
    }
    checkSecurity(state, GlobalObjectProxyObjectRef::AccessOperationType::Read, Optional<AtomicString>());
    m_target->enumeration(state, callback, data, shouldSkipSymbolKey);
}

bool GlobalObjectProxyObject::isExtensible(ExecutionState& state)
{
    if (crossOriginProperties(state)) {
        return true;
    }
    checkSecurity(state, GlobalObjectProxyObjectRef::AccessOperationType::Read, Optional<AtomicString>());
    return m_target->isExtensible(state);
}

bool GlobalObjectProxyObject::preventExtensions(ExecutionState& state)
{
    if (crossOriginProperties(state)) {
        return false;
    }
    checkSecurity(state, GlobalObjectProxyObjectRef::AccessOperationType::Write, Optional<AtomicString>());
    return m_target->preventExtensions(state);
}


} // namespace Escargot
