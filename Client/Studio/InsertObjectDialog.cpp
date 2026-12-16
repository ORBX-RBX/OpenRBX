#include "InsertObjectDialog.h"

#include "ReflectionMetadata.h"
#include "reflection/object.h"
#include "v8tree/Instance.h"
#include "v8tree/Service.h"

#include <QComboBox>
#include <QCompleter>
#include <QStringList>
#include <algorithm>
#include <set>
#include <string>

namespace {

void collectInsertableClasses(
	const RBX::Reflection::ClassDescriptor* descriptor,
	RBX::Instance* insertParent,
	std::set<std::string>& outNames
)
{
	if (!descriptor) {
		return;
	}

	if (descriptor->name.c_str() != nullptr && descriptor->name.c_str()[0] != '\0') {
		RBX::Reflection::Metadata::Class* metadata =
			RBX::Reflection::Metadata::Reflection::singleton()->getClass(descriptor, false);
		if (!metadata || metadata->browsable) {
			try {
				std::shared_ptr<RBX::Instance> probe =
					RBX::AbstractFactoryProduct<RBX::Instance>::create(descriptor->name);
				if (probe) {
					const bool isService = dynamic_cast<RBX::Service*>(probe.get()) != nullptr;
					if (isService || !insertParent || probe->canSetParent(insertParent)) {
						outNames.insert(descriptor->name.c_str());
					}
				}
			}
			catch (...) {
			}
		}
	}

	std::for_each(
		descriptor->derivedClasses_begin(),
		descriptor->derivedClasses_end(),
		[insertParent, &outNames](const RBX::Reflection::ClassDescriptor* derived) {
			collectInsertableClasses(derived, insertParent, outNames);
		}
	);
}

} // namespace

CInsertObjectDialog::CInsertObjectDialog(QWidget* pParent, RBX::Instance* insertParent)
	: CDialog(107, pParent), m_className(""), m_insertParent(insertParent), m_combo(nullptr)
{
}

CInsertObjectDialog::~CInsertObjectDialog() = default;

bool CInsertObjectDialog::OnInitDialog()
{
	m_combo = new QComboBox(this);
	m_combo->setEditable(true);
	m_combo->setInsertPolicy(QComboBox::NoInsert);
	m_combo->setMaxVisibleItems(20);

	std::set<std::string> classNames;
	collectInsertableClasses(&RBX::Reflection::ClassDescriptor::rootDescriptor(), m_insertParent, classNames);

	QStringList items;
	items.reserve(static_cast<int>(classNames.size()));
	for (const std::string& name : classNames) {
		items.append(QString::fromLocal8Bit(name.c_str()));
	}
	m_combo->addItems(items);

	if (QCompleter* completer = m_combo->completer()) {
		completer->setCompletionMode(QCompleter::PopupCompletion);
		completer->setFilterMode(Qt::MatchContains);
		completer->setCaseSensitivity(Qt::CaseInsensitive);
	}

	ReplaceDlgItem(1000, m_combo);

	int idx = m_combo->findText(m_className, Qt::MatchFixedString);
	if (idx >= 0) {
		m_combo->setCurrentIndex(idx);
	}
	else if (!m_className.isEmpty()) {
		m_combo->setCurrentText(m_className);
	}
	else if (m_combo->count() > 0) {
		m_combo->setCurrentIndex(0);
	}

	m_combo->setFocus();
	return CDialog::OnInitDialog();
}

void CInsertObjectDialog::OnOK()
{
	if (m_combo) {
		m_className = m_combo->currentText().trimmed();
	}
	CDialog::OnOK();
}
