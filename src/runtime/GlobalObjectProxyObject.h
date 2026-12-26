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

#ifndef __EscargotGlobalObjectProxyObject__
#define __EscargotGlobalObjectProxyObject__

#include "runtime/GlobalObject.h"
#include "api/EscargotPublic.h"

namespace Escargot {

class GlobalObjectProxyObject : public DerivedObject {
public:
    void* operator new(size_t size);
    void* operator new[](size_t size) = delete;
    GlobalObjectProxyObject(ExecutionState& state, GlobalObject* target, GlobalObjectProxyObjectRef::SecurityCheckCallback securityCheckCallback)
        : DerivedObject(state, Object::PrototypeIsNull)
        , m_target(target)
        , m_securityCheckCallback(securityCheckCallback)
        , m_accessControl(AccessControl::SecurityCheck)
    {
    }

    GlobalObjectProxyObject(ExecutionState& state, GlobalObject* target, GlobalObjectProxyObjectRef::SecurityCheckWithResult callback)
        : DerivedObject(state, Object::PrototypeIsNull)
        , m_target(target)
        , m_securityCheckWithResult(callback)
        , m_accessControl(AccessControl::SecurityCheckWithResult)
    {
    }

    GlobalObjectProxyObject(ExecutionState& state, Object* target, const GlobalObjectProxyObjectRef::CrossOriginHandler* crossOriginHandler)
        : DerivedObject(state, Object::PrototypeIsNull)
        , m_target(target)
        , m_crossOriginHandler(crossOriginHandler)
        , m_accessControl(AccessControl::CrossOriginHandler)
    {
    }

    Object* target()
    {
        return m_target;
    }

    void setTarget(Object* target)
    {
        m_target = target;
    }

    virtual bool isGlobalObjectProxyObject() const override
    {
        return true;
    }

    virtual ObjectGetResult get(ExecutionState& state, const ObjectPropertyName& P, const Value& receiver) override;
    virtual bool set(ExecutionState& state, const ObjectPropertyName& P, const Value& v, const Value& receiver) override;
    virtual ObjectHasPropertyResult hasProperty(ExecutionState& state, const ObjectPropertyName& propertyName) override;

    virtual ObjectGetResult getOwnProperty(ExecutionState& state, const ObjectPropertyName& P) override;

    virtual bool hasIndexedPropertyOutsideStructure() const override
    {
        // this object stores nothing of its own -- every access is forwarded to
        // the target global object, and its [[Prototype]] is the target's, not
        // the raw slot Object::prototypeChainMayHaveIndexedProperty() walks. so
        // the chain cannot be inspected through it and it counts as dirty
        return true;
    }

    virtual bool defineOwnProperty(ExecutionState& state, const ObjectPropertyName& P, const ObjectPropertyDescriptor& desc) override;
    virtual bool deleteOwnProperty(ExecutionState& state, const ObjectPropertyName& P) override;

    virtual Value getPrototype(ExecutionState&) override;
    virtual Object* getPrototypeObject(ExecutionState&) override;
    virtual bool setPrototype(ExecutionState& state, const Value& proto) override;

    virtual OwnPropertyKeyVector ownPropertyKeys(ExecutionState& state) override;
    virtual void enumeration(ExecutionState& state, bool (*callback)(ExecutionState& state, Object* self, const ObjectPropertyName&, const ObjectStructurePropertyDescriptor& desc, void* data), void* data, bool shouldSkipSymbolKey) override;

    virtual bool isExtensible(ExecutionState&) override;
    virtual bool preventExtensions(ExecutionState&) override;

    virtual bool hasOwnEnumeration() const override
    {
        return true;
    }

    virtual bool canUseOwnPropertyKeysFastPath() override
    {
        return false;
    }

    virtual bool isInlineCacheable() override
    {
        return false;
    }

protected:
    CompressibleHeapPointer<Object> m_target;

    // I use public type directly for performance
    union {
        GlobalObjectProxyObjectRef::SecurityCheckCallback m_securityCheckCallback;
        GlobalObjectProxyObjectRef::SecurityCheckWithResult m_securityCheckWithResult;
        const GlobalObjectProxyObjectRef::CrossOriginHandler* m_crossOriginHandler;
    };
    // tells which member of the union is set
    enum class AccessControl : uint8_t {
        SecurityCheck,
        SecurityCheckWithResult,
        CrossOriginHandler,
    };
    AccessControl m_accessControl;

    Optional<GlobalObjectProxyObject*> checkSecurity(ExecutionState& state, GlobalObjectProxyObjectRef::AccessOperationType type, Optional<AtomicString> name)
    {
        if (m_accessControl == AccessControl::CrossOriginHandler) {
            // crossOriginProperties() already checked the access
            return Optional<GlobalObjectProxyObject*>();
        }
        auto key = name ? OptionalRef<AtomicStringRef>(reinterpret_cast<AtomicStringRef*>(name.value().string())) : OptionalRef<AtomicStringRef>();
        Object* target = m_target;
        if (m_accessControl == AccessControl::SecurityCheckWithResult) {
            auto result = m_securityCheckWithResult((ExecutionStateRef*)&state, (GlobalObjectProxyObjectRef*)this, (GlobalObjectRef*)target, type, key);
            if (result) {
                ASSERT(type == GlobalObjectProxyObjectRef::Read && name);
                return reinterpret_cast<GlobalObjectProxyObject*>(result.value());
            }
        } else {
            m_securityCheckCallback((ExecutionStateRef*)&state, (GlobalObjectProxyObjectRef*)this, (GlobalObjectRef*)target, type, key);
        }
        return Optional<GlobalObjectProxyObject*>();
    }
    Optional<GlobalObjectProxyObject*> checkPropertyRead(ExecutionState& state, const ObjectPropertyName& property);

    // returns a value if the current realm must not reach the target
    Optional<Object*> crossOriginProperties(ExecutionState& state);
    ObjectGetResult crossOriginGetOwnProperty(ExecutionState& state, Object* exposed, const ObjectPropertyName& P);
    void denyCrossOriginAccess(ExecutionState& state);
};
} // namespace Escargot

#endif
