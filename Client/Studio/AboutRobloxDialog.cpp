#include "AboutRobloxDialog.h"

#include "Roblox.h"
#include "gpu/Device.h"

#include <G3D/System.h>
#include <string>

static const unsigned aboutTemplateId = 117;
static const unsigned aboutHtmlResourceId = 118;

CAboutRobloxDialog::CAboutRobloxDialog(QWidget* parent)
	: CRobloxDHtmlDialog(aboutTemplateId, aboutHtmlResourceId, parent)
{
}

void CAboutRobloxDialog::OnDocumentComplete()
{
	closeOnClick("ButtonOK", IDOK);

	setElementHtml("Version", QString::fromStdString(theApp.version()));

	std::string systemInfo;
	G3D::System::describeSystem(systemInfo);
	setElementHtml("systemInfo", QString::fromStdString(systemInfo));

	if (RBX::Gpu::Device* device = theApp.loadedDevice()) {
		const RBX::Gpu::Adapter& adapter = device->adapter();
		setElementHtml("api", QStringLiteral("Vulkan"));
		setElementHtml("glVersion", QString::fromStdString(adapter.version));
		setElementHtml("driverVersion", QString::fromStdString(adapter.driverVersion));
		setElementHtml("vendor", QString::fromStdString(adapter.vendor));
		setElementHtml("renderer", QString::fromStdString(adapter.renderer));
	}
	else {
		hideElement("glInfo");
	}
}
