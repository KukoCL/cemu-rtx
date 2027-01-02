#pragma once

#include "config/BotwShadows.h"
#include <wx/checkbox.h>
#include <wx/choice.h>
#include <wx/numformatter.h>
#include <wx/stattext.h>
#include <wx/timer.h>

namespace BotwShadows
{
	inline wxString StatusText(Status state)
	{
		switch (state)
		{
		case Status::Maps: return _("Shadow maps (graphics packs)");
		case Status::Soft: return _("Soft ray-traced shadows");
		case Status::Vulkan: return _("Shadow maps (Vulkan required)");
		case Status::Unsupported: return _("Shadow maps (Ray Query unavailable)");
		case Status::Disabled: return _("Shadow maps (RT disabled for this session)");
		case Status::Waiting: return _("Shadow maps (waiting for sunlight)");
		case Status::Shader: return _("Shadow maps (incompatible lighting shader)");
		case Status::Scene: return _("Shadow maps (scene unavailable)");
		default: return _("Breath of the Wild is not running.");
		}
	}

	class Dialog final : public wxDialog
	{
		wxTimer timer{this};
	public:
		explicit Dialog(wxWindow* parent, bool running) : wxDialog(parent, wxID_ANY, _("Projected shadows"))
		{
			const auto settings = Read();
			const int gap = FromDIP(10), width = FromDIP(436);
			auto* root = new wxBoxSizer(wxVERTICAL);
			auto* body = new wxBoxSizer(wxVERTICAL);
			root->Add(body, 1, wxALL | wxEXPAND, FromDIP(16));
			auto info = [&](const wxString& message) {
				auto* text = new wxStaticText(this, wxID_ANY, message);
				text->Wrap(width);
				text->SetMinSize(wxSize(width, -1));
				body->Add(text, 0, wxEXPAND | wxTOP, FromDIP(6));
				return text;
			};
			auto choice = [&](const wxString& title, wxBoxSizer* group) {
				group->Add(new wxStaticText(this, wxID_ANY, title), 0, wxTOP, gap);
				auto* field = new wxChoice(this, wxID_ANY);
				group->Add(field, 0, wxEXPAND | wxTOP, FromDIP(4));
				return field;
			};
			if (running)
			{
				info(_("Current shadows"))->SetFont(GetFont().Bold());
				auto* current = info(StatusText(status.load()));
				current->SetMinSize(wxSize(width, 2*GetCharHeight()+FromDIP(4)));
				Bind(wxEVT_TIMER, [this, current, width, last = status.load()](wxTimerEvent&) mutable {
					const auto state = status.load();
					if (last == state) return;
					last = state;
					current->SetLabel(StatusText(state));
					current->Wrap(width);
					Layout();
				});
				timer.Start(500);
			}
			auto* enabled = new wxCheckBox(this, wxID_ANY, _("Enable ray-traced shadows in Breath of the Wild"));
			enabled->SetValue(settings.trace());
			body->Add(enabled, 0, wxTOP, gap);
			auto* rays = new wxBoxSizer(wxVERTICAL);
			body->Add(rays, 0, wxEXPAND);
			auto* radius = choice(_("Sun radius (softness)"), rays);
			for (int angle : Radii)
			{
				const auto degrees = wxNumberFormatter::ToString(angle/100., 2, wxNumberFormatter::Style_None);
				int index = radius->Append(wxString::Format(_(L"%s°"), degrees));
				if (angle == settings.radius) radius->SetSelection(index);
			}
			auto* samples = choice(_("Quality (samples per pixel)"), rays);
			for (int count : Samples)
			{
				int index = samples->Append(count == Samples.back() ? _("16 (reference)") : wxNumberFormatter::ToString(long(count)));
				if (count == settings.samples) samples->SetSelection(index);
			}
			auto* distance = choice(_("Ray-traced shadow distance"), rays);
			const wxString distanceLabels[] = {
				_("Low (%d units)"), _("Medium (%d units)"), _("High (%d units)"),
				_("Very high (%d units)"), _("Ultra (%d units)"), _("Extreme (%d units)"),
				_("Maximum (%d units)")
			};
			static_assert(std::size(distanceLabels) == RayDistances.size());
			for (size_t i = 0; i < RayDistances.size(); ++i)
			{
				int index = distance->Append(wxString::Format(distanceLabels[i], RayDistances[i]));
				if (RayDistances[i] == settings.rayDistance) distance->SetSelection(index);
			}
			auto* hint = info(_("Beyond this distance from the camera, the game uses shadow maps. Active graphics packs still apply."));
			info(_("Requires Vulkan. Changes apply the next time you start Breath of the Wild."));
			body->Add(CreateSeparatedButtonSizer(wxOK | wxCANCEL), 0, wxEXPAND | wxTOP, gap);
			FindWindow(wxID_OK)->SetLabel(_("Save"));
			FindWindow(wxID_CANCEL)->SetLabel(_("Cancel"));
			SetSizer(root);
			auto sync = [=, this] {
				const bool trace = enabled->GetValue();
				body->Show(rays, trace, true);
				hint->Show(trace);
				Fit();
				Layout();
			};
			sync();
			enabled->Bind(wxEVT_CHECKBOX, [sync](wxCommandEvent&) { sync(); });
			Bind(wxEVT_BUTTON, [=, this](wxCommandEvent&) {
				auto updated = settings;
				updated.mode = enabled->GetValue() ? Mode::Soft : Mode::Maps;
				updated.rayDistance = RayDistances[distance->GetSelection()];
				updated.radius = Radii[radius->GetSelection()];
				updated.samples = Samples[samples->GetSelection()];
				if (Save(updated))
					EndModal(wxID_OK);
				else
					wxMessageBox(_("Could not save shadow settings."), _("Projected shadows"), wxOK | wxICON_ERROR, this);
			}, wxID_OK);
			CentreOnParent();
		}
	};
}
