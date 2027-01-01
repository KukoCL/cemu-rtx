#pragma once

#include "config/BotwShadows.h"
#include <wx/choice.h>
#include <wx/stattext.h>

namespace BotwShadows
{
	class Dialog final : public wxDialog
	{
	public:
		explicit Dialog(wxWindow* parent) : wxDialog(parent, wxID_ANY, _("Projected shadows"))
		{
			const auto settings = Read();
			const int gap = FromDIP(10);
			auto* root = new wxBoxSizer(wxVERTICAL);
			auto* body = new wxBoxSizer(wxVERTICAL);
			root->Add(body, 1, wxALL | wxEXPAND, FromDIP(16));
			auto addInfo = [&](const wxString& message) {
				auto* text = new wxStaticText(this, wxID_ANY, message);
				text->Wrap(FromDIP(420));
				body->Add(text, 0, wxEXPAND | wxTOP, FromDIP(6));
			};
			auto* enabled = new wxCheckBox(this, wxID_ANY, _("Enable ray-traced shadows in Breath of the Wild"));
			enabled->SetValue(settings.enabled);
			body->Add(enabled, 0, wxEXPAND);
			addInfo(_("Requires Vulkan. When enabled, this setting overrides shadow graphics packs."));
			auto* label = new wxStaticText(this, wxID_ANY, _("Ray-traced shadow distance"));
			body->Add(label, 0, wxTOP, gap);
			auto* distance = new wxChoice(this, wxID_ANY);
			for (int units : RayDistances)
			{
				const int index = distance->Append(wxString::Format(_("%d units"), units));
				if (units == settings.rayDistance)
					distance->SetSelection(index);
			}
			body->Add(distance, 0, wxEXPAND | wxTOP, FromDIP(4));
			addInfo(_("Distance is measured from the camera. Beyond this range, the game uses its original shadows."));
			addInfo(_("The default is 80 units. Longer distances may reduce frame rates. Changes apply the next time you start the game."));
			auto sync = [=] {
				label->Enable(enabled->IsChecked());
				distance->Enable(enabled->IsChecked());
			};
			sync();
			enabled->Bind(wxEVT_CHECKBOX, [sync](wxCommandEvent&) { sync(); });
			body->Add(CreateSeparatedButtonSizer(wxOK | wxCANCEL), 0, wxEXPAND | wxTOP, gap);
			FindWindow(wxID_OK)->SetLabel(_("Save"));
			FindWindow(wxID_CANCEL)->SetLabel(_("Cancel"));
			Bind(wxEVT_BUTTON, [this, enabled, distance, settings](wxCommandEvent&) {
				auto updated = settings;
				updated.enabled = enabled->IsChecked();
				updated.rayDistance = RayDistances[distance->GetSelection()];
				if (Save(updated))
					EndModal(wxID_OK);
				else
					wxMessageBox(_("Could not save shadow settings."), _("Projected shadows"), wxOK | wxICON_ERROR, this);
			}, wxID_OK);
			SetSizerAndFit(root);
			CentreOnParent();
		}
	};
}
