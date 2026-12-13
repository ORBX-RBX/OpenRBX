#ifndef MULTIPLAYERPANE_H
#define MULTIPLAYERPANE_H

#include "RobloxWnd.h"

#include <memory>

class CChatPrompt;
class CRobloxApp;

namespace RBX {
class DataModel;
}

class CMultiPlayerPane : public CRobloxWnd::Overlay
{
public:
	CMultiPlayerPane();
	~CMultiPlayerPane();

	void create(CRobloxApp& app, CRobloxWnd& parent, RBX::DataModel* dataModel);
	CChatPrompt* chatPrompt() const { return m_chatPrompt.get(); }

	void render(RBX::Adorn* adorn) override;

private:
	std::unique_ptr<CChatPrompt> m_chatPrompt;
};

#endif // MULTIPLAYERPANE_H
