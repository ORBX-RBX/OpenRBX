#ifndef COMMANDLINECOMBOBOX_H
#define COMMANDLINECOMBOBOX_H

#include <QComboBox>
#include <functional>

class QLabel;

class CommandLineComboBox : public QComboBox
{
public:
	CommandLineComboBox(QLabel* caption, QWidget* parent, std::function<void()> execute);

	QSize sizeHint() const override;
	QSize minimumSizeHint() const override;
	void showPopup() override;
	void hidePopup() override;

private:
	QLabel* m_caption;
	std::function<void()> m_execute;
	bool m_closing = false;
};

#endif // COMMANDLINECOMBOBOX_H
