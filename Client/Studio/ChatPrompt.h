#ifndef CHATPROMPT_H
#define CHATPROMPT_H

#include "ChatEnter.h"

#include <QPlainTextEdit>
#include <memory>

namespace RBX {
class DataModel;

namespace Network {
class Players;
}
} // namespace RBX

class CChatPrompt : public QPlainTextEdit
{
public:
	explicit CChatPrompt(QWidget* parent);
	~CChatPrompt() override;

	void setDataModel(RBX::DataModel* dataModel, QWidget* parent);
	void activate();

protected:
	void keyPressEvent(QKeyEvent* event) override;
	void focusInEvent(QFocusEvent* event) override;
	void focusOutEvent(QFocusEvent* event) override;

private:
	void clearPromptText();
	void CtlColor();

	QWidget* m_viewport;
	std::shared_ptr<ChatEnter> m_chatEnter;
	std::shared_ptr<RBX::DataModel> m_dataModel;
	RBX::Network::Players* m_players;
};

#endif // CHATPROMPT_H
