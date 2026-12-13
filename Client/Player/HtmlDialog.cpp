#include "HtmlDialog.h"

#include "platform/Window.h"

#include <algorithm>
#include <iterator>

struct DialogTemplate
{
	unsigned id;
	int cx;
	int cy;
	const char* caption;
};

static const DialogTemplate dialogTemplates[] = {
	{123, 232, 143, "About OpenRBX Player"},
	{124, 353, 121, "OpenRBX Player"},
};

static const int dialogBaseUnitX = 6;
static const int dialogBaseUnitY = 13;

static int mapDialogUnits(int units, int baseUnit, int divisor)
{
	return (units * baseUnit + divisor / 2) / divisor;
}

CRobloxDHtmlDialog::CRobloxDHtmlDialog(CRobloxApp& app, unsigned templateId, const std::string& url)
	: CHtmlView(app), m_templateId(templateId), m_url(url)
{
}

void CRobloxDHtmlDialog::setExternal(std::shared_ptr<CExternal> external)
{
	m_external = std::move(external);
}

std::shared_ptr<CExternal> CRobloxDHtmlDialog::OnGetExternal()
{
	return m_external;
}

bool CRobloxDHtmlDialog::createModal(RBX::Platform::Window& parent)
{
	const DialogTemplate* resource =
		std::find_if(std::begin(dialogTemplates), std::end(dialogTemplates), [this](const DialogTemplate& candidate) {
			return candidate.id == m_templateId;
		});
	if (resource == std::end(dialogTemplates)) {
		return false;
	}
	const int dialogWidth = mapDialogUnits(resource->cx, dialogBaseUnitX, 4);
	const int dialogHeight = mapDialogUnits(resource->cy, dialogBaseUnitY, 8);

	int parentX = 0;
	int parentY = 0;
	int parentWidth = 0;
	int parentHeight = 0;
	parent.position(parentX, parentY);
	parent.size(parentWidth, parentHeight);

	if (!createFrame(
			RBX::Platform::WindowStyle::Dialog,
			parent,
			parentX + (parentWidth - dialogWidth) / 2,
			parentY + (parentHeight - dialogHeight) / 2,
			dialogWidth,
			dialogHeight
		)) {
		return false;
	}

	frame()->setTitle(resource->caption);
	frame()->setModal(true);
	Navigate(m_url);
	return true;
}
