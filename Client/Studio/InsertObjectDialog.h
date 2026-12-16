#ifndef INSERTOBJECTDIALOG_H
#define INSERTOBJECTDIALOG_H

#include "Dialog.h"

class QComboBox;

namespace RBX {
class Instance;
}

class CInsertObjectDialog : public CDialog
{
public:
	CInsertObjectDialog(QWidget* pParent = nullptr, RBX::Instance* insertParent = nullptr);
	~CInsertObjectDialog() override;

	QString m_className;

protected:
	bool OnInitDialog() override;
	void OnOK() override;

private:
	RBX::Instance* m_insertParent;
	QComboBox* m_combo;
};

#endif // INSERTOBJECTDIALOG_H
