#include "MultiPlayerPane.h"

#include "ChatPrompt.h"

CMultiPlayerPane::CMultiPlayerPane() = default;

CMultiPlayerPane::~CMultiPlayerPane() = default;

void CMultiPlayerPane::create(CRobloxApp& app, CRobloxWnd& parent, RBX::DataModel* dataModel)
{
	m_chatPrompt.reset(new CChatPrompt(app, parent));
	m_chatPrompt->setDataModel(dataModel);
}

void CMultiPlayerPane::render(RBX::Adorn* adorn)
{
	if (m_chatPrompt) {
		m_chatPrompt->render(adorn);
	}
}
