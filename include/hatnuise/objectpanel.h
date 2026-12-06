/*
    Copyright (c) 2020 - current, Evgeny Sidorov (decfile.com), All rights reserved.

    Distributed under the Boost Software License, Version 1.0. (See accompanying
    file LICENSE or copy at http://www.boost.org/LICENSE_1_0.txt)

*/

/****************************************************************************/
/*

*/
/** @file hatnuise/objectpanel.h
  *
  */

/****************************************************************************/

#ifndef HATNUISEOBJECTPANEL_H
#define HATNUISEOBJECTPANEL_H

#include <map>
#include <memory>
#include <type_traits>

#include <QPointer>
#include <QDateTime>
#include <QDate>
#include <QTime>
#include <QTimeZone>

#include <hatn/common/clockoffset.h>
#include <hatn/dataunit/tags.h>
#include <hatn/db/update.h>

#include <uise/desktop/valuewidget.hpp>
#include <uise/desktop/editablepanel.hpp>

#include <hatnuise/hatnuise.h>
#include <hatnuise/string.h>

HATN_UISE_NAMESPACE_BEGIN

HDU_TAG_DECLARE(FieldConfig)

struct ObjectPanelField
{
    using Widget=UISE_DESKTOP_NAMESPACE::AbstractValueWidget;

    int id;
    QPointer<Widget> widget;
    int idInPanel;

    ObjectPanelField(
        int fieldId=-1,
        Widget* widget=nullptr
    ) : id(fieldId),
        widget(widget),
        idInPanel(-1)
    {}
};

class ObjectPanelFieldFactory
{
    public:

        using Field=ObjectPanelField;
        using Builder=std::function<Field (int id)>;

        Field makePanelField(int type, int id) const
        {
            auto b=builder(type);
            if (!b)
            {
                return Field{};
            }
            return b(id);
        }

        template <typename T>
        Field makePanelField(T type, int id) const
        {
            return makePanelField(static_cast<int>(type),id);
        }

        Builder builder(int type) const
        {
            auto it=m_builders.find(type);
            if (it!=m_builders.end())
            {
                return it->second;
            }
            return Builder{};
        }

        void registerType(int type, Builder builder)
        {
            m_builders.emplace(type,std::move(builder));
        }

        template <typename T>
        void registerType(T type, Builder builder)
        {
            registerType(static_cast<int>(type),std::move(builder));
        }

        void merge(const ObjectPanelFieldFactory& other)
        {
            for (const auto& it: other.m_builders)
            {
                registerType(it.first,it.second);
            }
        }

    private:

        std::map<int,Builder> m_builders;
};


class HATN_UISE_EXPORT AbstractObjectPanel : public QObject
{
    Q_OBJECT

    public:

        using Field=ObjectPanelField;
        using Widget=typename Field::Widget;

        using QObject::QObject;

        void setPanel(UISE_DESKTOP_NAMESPACE::AbstractEditablePanel* panel)
        {
            m_panel=panel;
            connect(
                panel,
                SIGNAL(destroyed()),
                this,
                SLOT(deleteLater())
            );
        }

        void addField(Field field)
        {
            auto id=field.id;
            auto it=m_fields.emplace(id,std::move(field));
            Assert(it.second,"Duplicate field in object the panel");
            doAddField(it.first->second);
        }

        Field* field(int id)
        {
            auto it=m_fields.find(id);
            if (it!=m_fields.end())
            {
                return &it->second;
            }
            return nullptr;
        }

        const Field* field(int id) const
        {
            auto it=m_fields.find(id);
            if (it!=m_fields.end())
            {
                return &it->second;
            }
            return nullptr;
        }

        /**
         * @brief Reset every field's widget to its empty state.
         *
         * NOTE this used to be `it.second.widget.clear()`, which clears the QPointer - i.e. it
         * made the panel FORGET its widgets instead of clearing them. Two things went wrong with
         * that: the displayed values stayed on screen (loadPanel(nullptr) is exactly the "show
         * nothing" path, so a section cleared server-side kept rendering its old value), and the
         * field was detached for good, so every later loadPanel()/savePanel() skipped it - both
         * setField() and getField() bail out on a null widget. Clear the widget, keep the pointer.
         */
        void clearAll()
        {
            for (auto&& it: m_fields)
            {
                if (!it.second.widget.isNull())
                {
                    it.second.widget->clear();
                }
            }
        }

        UISE_DESKTOP_NAMESPACE::AbstractEditablePanel* panel() const
        {
            return m_panel;
        }

    protected:

        virtual void doAddField(Field& field) =0;

        std::map<int,Field> m_fields;

        UISE_DESKTOP_NAMESPACE::AbstractEditablePanel* m_panel;
};

//! @todo Support bool and repeated fields

class HATN_UISE_EXPORT ObjectPanel : public AbstractObjectPanel
{
    Q_OBJECT

    public:

        using AbstractObjectPanel::AbstractObjectPanel;

    protected:

        virtual void doAddField(Field& field) override
        {
            auto idInPanel=panel()->addValueWidget(field.widget);
            field.idInPanel=idInPanel;
        }
};

namespace detail {

//! True for a field that holds a nested unit: it has no panel widget and cannot be set from a QVariant.
template <typename Field, typename=void>
struct IsUnitField : std::false_type
{
};

template <typename Field>
struct IsUnitField<Field,std::void_t<typename Field::isUnitType>> : std::bool_constant<Field::isUnitType::value>
{
};

}

class HATN_UISE_EXPORT ObjectPanelHelper
{
    public:

        using Field=ObjectPanelField;
        using Widget=typename Field::Widget;

        ObjectPanelHelper();

        void setFactory(std::shared_ptr<ObjectPanelFieldFactory> factory)
        {
            m_factory=std::move(factory);
        }

        std::shared_ptr<ObjectPanelFieldFactory> factory() const
        {
            return m_factory;
        }

        void mergeFactory(std::shared_ptr<ObjectPanelFieldFactory> factory)
        {
            if (!m_factory)
            {
                m_factory=std::move(factory);
            }
            else
            {
                m_factory->merge(*factory);
            }
        }

        //! @todo Test hatn <-> qt conversions

        template <typename ObjectField>
        static auto toQtType(const ObjectField& objField)
        {
            if constexpr (!std::is_same_v<typename ObjectField::isRepeatedType,std::false_type>)
            {
                //! @todo implement array fields
                return 0;
            }
            else
            {
                if constexpr (HATN_DATAUNIT_NAMESPACE::types::IsSignedInt<ObjectField::typeId>.value)
                {
                    return static_cast<int64_t>(objField.value());
                }
                else if constexpr (HATN_DATAUNIT_NAMESPACE::types::IsUnsignedInt<ObjectField::typeId>.value)
                {
                    return static_cast<uint64_t>(objField.value());
                }
                else if constexpr (HATN_DATAUNIT_NAMESPACE::types::IsString<ObjectField::typeId>.value)
                {
                    return stdToQString(std::string(objField.value()));
                }
                else if constexpr (HATN_DATAUNIT_NAMESPACE::types::IsDouble<ObjectField::typeId>.value)
                {
                    return static_cast<double>(objField.value());
                }
                else if constexpr (ObjectField::typeId==HATN_DATAUNIT_NAMESPACE::ValueType::DateTime)
                {
                    QDateTime dt;
                    const auto& fdt=objField.value();
                    QTimeZone tz(fdt.timezoneSeconds());
                    // shown in the frame of the device clock; the write-back below undoes it
                    dt.setMSecsSinceEpoch(HATN_COMMON_NAMESPACE::toDeviceFrame(fdt).toEpochMs());
                    return dt;
                }
                else if constexpr (ObjectField::typeId==HATN_DATAUNIT_NAMESPACE::ValueType::Time)
                {
                    const auto& ftm=objField.value();
                    QTime tm{ftm.hour(),ftm.minute(),ftm.second(),ftm.millisecond()};
                    return tm;
                }
                else if constexpr (ObjectField::typeId==HATN_DATAUNIT_NAMESPACE::ValueType::Date)
                {
                    const auto& fdt=objField.value();
                    QDate dt{fdt.year(),fdt.month(),fdt.day()};
                    return dt;
                }
                else if constexpr (ObjectField::typeId==HATN_DATAUNIT_NAMESPACE::ValueType::ObjectId)
                {
                    return stdToQString(objField.value().toString());
                }
                else
                {
                    return 0;
                }
            }
        }

        template <typename ObjectField>
        static auto toHatnType(const ObjectField& /*objField*/, const QVariant& value)
        {
            if constexpr (HATN_DATAUNIT_NAMESPACE::types::IsInt64<ObjectField::typeId>.value)
            {
                return value.toLongLong();
            }
            else if constexpr (HATN_DATAUNIT_NAMESPACE::types::IsSignedInt<ObjectField::typeId>.value)
            {
                return static_cast<typename ObjectField::type>(value.toInt());
            }
            else if constexpr (HATN_DATAUNIT_NAMESPACE::types::IsUInt64<ObjectField::typeId>.value)
            {
                return value.toULongLong();
            }
            else if constexpr (HATN_DATAUNIT_NAMESPACE::types::IsUnsignedInt<ObjectField::typeId>.value)
            {
                return static_cast<typename ObjectField::type>(value.toUInt());
            }
            else if constexpr (HATN_DATAUNIT_NAMESPACE::types::IsString<ObjectField::typeId>.value)
            {
                return qStringToStd(value.toString());
            }
            else if constexpr (HATN_DATAUNIT_NAMESPACE::types::IsDouble<ObjectField::typeId>.value)
            {
                return value.toDouble();
            }
            else if constexpr (ObjectField::typeId==HATN_DATAUNIT_NAMESPACE::ValueType::DateTime)
            {
                auto v=value.toDateTime();
                v=v.toUTC();
                auto dt=HATN_COMMON_NAMESPACE::fromDeviceFrame(
                    HATN_COMMON_NAMESPACE::DateTime::fromEpochMs(v.toMSecsSinceEpoch())
                );
                return dt;
            }
            else if constexpr (ObjectField::typeId==HATN_DATAUNIT_NAMESPACE::ValueType::Time)
            {
                auto v=value.toTime();
                HATN_COMMON_NAMESPACE::Time tm{v.hour(),v.minute(),v.second(),v.msec()};
                return tm;
            }
            else if constexpr (ObjectField::typeId==HATN_DATAUNIT_NAMESPACE::ValueType::Date)
            {
                auto v=value.toDate();
                HATN_COMMON_NAMESPACE::Date dt{v.year(),v.month(),v.day()};
                return dt;
            }
            else if constexpr (ObjectField::typeId==HATN_DATAUNIT_NAMESPACE::ValueType::ObjectId)
            {
                auto v=value.toString();
                auto oid=HATN_DATAUNIT_NAMESPACE::ObjectId::fromString(qStringToStd(v));
                if (!oid)
                {
                    return oid.takeValue();
                }
                return HATN_DATAUNIT_NAMESPACE::ObjectId{};
            }
            else
            {
                return typename ObjectField::type{};
            }
        }

        template <typename ObjectFieldC>
        Field makeField(const ObjectFieldC& /*objField*/) const
        {
            using fieldType=typename std::decay_t<ObjectFieldC>::type;
            return m_factory->makePanelField(fieldType::valueTypeId(),fieldType::id());
        }

        template <typename ObjectFieldC>
        Field makeField(const ObjectFieldC& /*objField*/, int explicitType) const
        {
            using fieldType=typename std::decay_t<ObjectFieldC>::type;
            return m_factory->makePanelField(explicitType,fieldType::id());
        }

        template <typename ObjectField>
        static void setField(Field& field, const ObjectField& objField)
        {
            if (!field.widget)
            {
                return;
            }
            field.widget->setVariantValue(toQtType(objField));
        }

        template <typename ObjectField>
        static void getField(const Field& field, ObjectField& objField)
        {
            if constexpr (std::decay_t<ObjectField>::isRepeatedType::value || detail::IsUnitField<std::decay_t<ObjectField>>::value)
            {
                // skip repeated fields and fields that hold a nested unit
            }
            else
            {
                if (!field.widget)
                {
                    return;
                }
                auto val=toHatnType(objField,field.widget->variantValue());
                objField.set(std::move(val));
            }
        }

        template <typename UnitTags>
        void constructPanel(const UnitTags& unitTags, AbstractObjectPanel* panel) const
        {
            auto* factory=m_factory.get();
            hana::for_each(
                unitTags,
                [factory,panel](const auto& x)
                {
                    const auto& objField=hana::first(x);
                    const auto& fieldTags=hana::second(x);
                    using fieldType=typename std::decay_t<decltype(objField)>::type;

                    Field field;

                    auto cfg=HDU_EXTRACT_FIELD_TAG(fieldTags,FieldConfig);
                    if (cfg.hasProperty(UISE_DESKTOP_NAMESPACE::ValueWidgetProperty::ExplicitType))
                    {
                        field=factory->makePanelField(cfg.property(UISE_DESKTOP_NAMESPACE::ValueWidgetProperty::ExplicitType).toInt(),fieldType::id());
                    }
                    else
                    {
                        field=factory->makePanelField(fieldType::valueTypeId(),fieldType::id());
                    }

                    if (!field.widget)
                    {
                        return;
                    }

                    field.widget->setConfig(std::move(cfg));
                    panel->addField(std::move(field));
                }
            );
        }

        template <typename UnitT>
        void loadPanel(const UnitT* unit, AbstractObjectPanel* panel) const
        {
            if (unit==nullptr)
            {
                panel->clearAll();
                return;
            }

            unit->iterateConst(
                [panel](const auto& field)
                {
                    auto panelField=panel->field(field.fieldId());
                    if (panelField!=nullptr)
                    {
                        setField(*panelField,field);
                    }
                    return true;
                }
            );
        }

        template <typename UnitT>
        void savePanel(UnitT* unit, const AbstractObjectPanel* panel) const
        {
            unit->iterate(
                [panel](auto& field)
                {
                    auto panelField=panel->field(field.fieldId());
                    if (panelField!=nullptr)
                    {
                        getField(*panelField,field);
                    }
                    return true;
                }
            );
        }

        template <typename UnitT>
        HATN_DB_NAMESPACE::update::Request getUpdateRequest(const UnitT* /*unit*/, const AbstractObjectPanel* /*panel*/) const
        {
            //! @todo critical: Implement getUpdateRequest()
            return HATN_DB_NAMESPACE::update::Request{};
        }

    private:

        std::shared_ptr<ObjectPanelFieldFactory> m_factory;
};

std::shared_ptr<ObjectPanelFieldFactory> HATN_UISE_EXPORT defaultObjectPanelFieldFactory();

HATN_UISE_NAMESPACE_END

#endif // HATNUISEOBJECTPANEL_H
