#pragma once

#include "Cafe/HW/Latte/Renderer/HdrOutput.h"
#include "config/CemuConfig.h"
#include "Cafe/HW/Latte/Renderer/Vulkan/HdrGaming.h"
#include <wx/dcbuffer.h>
#include <wx/display.h>
#include <wx/statline.h>
#include <wx/wx.h>

// False colour map and histogram of the TV signal, never composited into the game.
class HdrSignalPanel final : public wxPanel
{
	std::shared_ptr<const HdrOutput::Frame> m_frame;

	static wxColour Colour(float fraction)
	{
		// Match the colour ramp on the map and the linear histogram axis.
		constexpr int stops[][3] = {{0, 0, 0}, {40, 88, 200}, {25, 206, 195}, {255, 220, 75}, {255, 72, 48}};
		const float t = 4 * std::sqrt(std::clamp(fraction, 0.0f, 1.0f));
		const int i = std::min(3, int(t));
		auto channel = [&](int c) { return int(std::lerp(float(stops[i][c]), float(stops[i + 1][c]), t - i)); };
		return wxColour(channel(0), channel(1), channel(2));
	}

	void Paint(wxPaintEvent&)
	{
		wxAutoBufferedPaintDC dc(this);
		dc.SetBackground(wxBrush(GetBackgroundColour()));
		dc.Clear();
		if (!m_frame)
			return;

		const auto& frame = *m_frame;
		const auto& samples = frame.samples;
		const int gap = FromDIP(10);
		const int width = GetClientSize().x;
		const int height = GetClientSize().y;
		const int half = (width - gap) / 2;
		const int chart = height - 2 * dc.GetCharHeight() - gap;
		const int strideX = (frame.width + 319) / 320;
		const int strideY = (frame.height + 179) / 180;
		wxImage map((frame.width + strideX - 1) / strideX, (frame.height + strideY - 1) / strideY);
		for (int y = 0; y < map.GetHeight(); ++y)
			for (int x = 0; x < map.GetWidth(); ++x)
			{
				auto colour = Colour(samples.nits[y][x] / frame.peak);
				map.SetRGB(x, y, colour.Red(), colour.Green(), colour.Blue());
			}

		const double scale = std::min(double(half) / frame.width, double(chart) / frame.height);
		const int w = std::max(1, int(frame.width * scale));
		const int h = std::max(1, int(frame.height * scale));
		dc.DrawBitmap(wxBitmap(map.Scale(w, h)), (half - w) / 2, (chart - h) / 2);

		uint32_t bins[65]{};
		for (const auto& stripe : samples.counts)
			for (int i = 0; i < 65; ++i)
				bins[i] += stripe[i];
		const auto maximum = *std::max_element(bins, bins + 64);
		const int left = half + gap;
		dc.SetPen(*wxTRANSPARENT_PEN);
		dc.SetBrush(*wxBLACK_BRUSH);
		dc.DrawRectangle(left, 0, half, chart);
		for (int i = 0; i < 64; ++i)
		{
			const int bar = maximum ? int((chart - gap) * std::log1p(bins[i]) / std::log1p(maximum)) : 0;
			dc.SetBrush(wxBrush(Colour((i + 0.5f) / 64)));
			dc.DrawRectangle(left + i * half / 64, chart - gap - bar, half / 64, bar);
			dc.DrawRectangle(left + i * half / 64, chart - gap / 2, (i + 1) * half / 64 - i * half / 64, gap / 2);
		}
		dc.SetTextForeground(GetForegroundColour());
		dc.DrawText(wxString::Format(_("%d nits"), 0), left, chart);
		auto peak = wxString::Format(_("%d nits"), int(frame.peak));
		dc.DrawText(peak, width - dc.GetTextExtent(peak).x, chart);
		auto mid = wxString::Format(_("%d nits"), int(frame.peak / 2));
		dc.DrawText(mid, left + (half - dc.GetTextExtent(mid).x) / 2, chart);
		const double percent = 100.0 * bins[64] / (double(frame.width) * frame.height);
		dc.DrawText(wxString::Format(_("Pixels at peak: %s%%"), wxString::Format("%.3f", percent)), 0, chart);
	}

public:
	explicit HdrSignalPanel(wxWindow* parent) : wxPanel(parent)
	{
		SetBackgroundStyle(wxBG_STYLE_PAINT);
		SetMinSize(FromDIP(wxSize(480, 166)));
		Bind(wxEVT_PAINT, &HdrSignalPanel::Paint, this);
	}

	void UpdateSignal()
	{
		m_frame = HdrOutput::latest.exchange(nullptr);
		Refresh();
	}
};

class HdrSettingsDialog final : public wxDialog
{
	using Calibration = HdrOutput::Calibration;
	struct Row
	{
		wxSlider* slider;
		wxStaticText* value;
	};
	Row m_paper, m_peak, m_midtones, m_contrast, m_vibrance;
	bool m_plusAvailable = false;
	int m_manualPeak = 1000;
	int m_monitorPeak = 0;
	float m_activePeak = 0;
	wxStaticText* m_peakHint;
	wxCheckBox *m_enabled, *m_botw, *m_plus, *m_compare, *m_diagnostics;
	wxStaticText* m_status;
	HdrSignalPanel* m_signal;
	wxTimer m_timer{this};
	const bool m_running;
	Calibration m_draft;
	bool m_comparing = false;
	HdrOutput::Format m_format = HdrOutput::Format::SDR;

	Calibration Values() const
	{
		return {m_paper.slider->GetValue(), m_manualPeak, m_midtones.slider->GetValue(),
		        m_contrast.slider->GetValue(), m_vibrance.slider->GetValue(), m_botw->IsChecked(), m_plus->IsChecked()};
	}

	static Calibration Saved()
	{
		auto& c = GetConfig();
		return {c.hdrPaper, c.hdrPeak, c.hdrMidtonesEV100, c.hdrContrast, c.hdrVibrance, c.hdrBotwHighlights, c.hdr10PlusGaming};
	}

	static void Store(const Calibration& values, bool enabled)
	{
		auto& c = GetConfig();
		c.hdrEnabled = enabled;
		c.hdrPaper = values.paper;
		c.hdrPeak = values.peak;
		c.hdrMidtonesEV100 = values.midtonesEV100;
		c.hdrContrast = values.contrast;
		c.hdrVibrance = values.vibrance;
		c.hdrBotwHighlights = values.botwHighlights;
	}

	void SetValues(const Calibration& values)
	{
		m_paper.slider->SetValue(values.paper);
		m_manualPeak = values.peak;
		m_midtones.slider->SetValue(values.midtonesEV100);
		m_contrast.slider->SetValue(values.contrast);
		m_vibrance.slider->SetValue(values.vibrance);
		m_botw->SetValue(values.botwHighlights);
	}

	void RefreshPreview()
	{
		using namespace HdrOutput;
		const auto output = format.load();
		const bool live = m_running && output != Format::SDR;
		m_format = output;
		if (!live)
			m_compare->SetValue(false);
		if (m_comparing != m_compare->IsChecked())
		{
			m_comparing = m_compare->IsChecked();
			if (m_comparing)
				m_draft = Values();
			const auto values = m_comparing ? Saved() : m_draft;
			m_plus->SetValue(m_plusAvailable && values.useDisplayPeak);
			SetValues(values);
		}
		FindWindow(wxID_OK)->Enable(!m_comparing);
		m_enabled->Enable(!m_comparing);
		m_plus->Enable(m_plusAvailable && m_enabled->IsChecked() && !m_comparing);
		const bool edit = (live || m_enabled->IsChecked()) && !m_comparing;
		for (auto row : {m_paper, m_midtones, m_contrast, m_vibrance})
			row.slider->Enable(edit);
		m_activePeak = displayPeak.load();
		const bool automatic = m_plus->IsChecked();
		const int detected = live ? int(std::lround(m_activePeak)) : m_monitorPeak;
		const int shownPeak = automatic && detected ? detected : m_manualPeak;
		m_peak.slider->Enable(edit && !automatic);
		if (m_peak.slider->GetMin() != std::min(200, shownPeak) || m_peak.slider->GetMax() != std::max(4000, shownPeak))
			m_peak.slider->SetRange(std::min(200, shownPeak), std::max(4000, shownPeak));
		m_peak.slider->SetValue(shownPeak);
		m_peakHint->SetLabel(detected ? _("HDR10+ uses the peak brightness reported by the display.")
			: _("Display peak unavailable. HDR10+ uses the manual value."));
		m_peakHint->Wrap(FromDIP(480));
		m_peakHint->Show(automatic);
		m_botw->Enable(edit);
		FindWindow(wxID_RESET)->Enable(edit);
		m_compare->Enable(live);
		m_diagnostics->Enable(live && canCapture);
		if (!m_diagnostics->IsEnabled())
			m_diagnostics->SetValue(false);
		if (m_running)
		{
			const wxString name = output == Format::HDR10 ? L"HDR10" : live ? L"scRGB" : L"SDR";
			m_status->SetLabel(wxString::Format(_("Output signal (%s)"), name));
		}
		const auto values = Values();
		m_paper.value->SetLabel(wxString::Format(_("%d nits"), std::min(values.paper, shownPeak)));
		m_peak.value->SetLabel(wxString::Format(_("%d nits"), shownPeak));
		const auto ev = wxString::Format(values.midtonesEV100 ? "%+.2f" : "%.2f", values.midtonesEV100 / 100.0);
		m_midtones.value->SetLabel(wxString::Format(_("%s EV"), ev));
		m_contrast.value->SetLabel(wxString::Format(_("%d%%"), values.contrast));
		m_vibrance.value->SetLabel(wxString::Format(_("%d%%"), values.vibrance));
		preview.store(live && !m_comparing ? std::make_shared<Calibration>(values) : nullptr);
		request = 0;
		latest.store(nullptr);
		m_signal->UpdateSignal();
		m_signal->Show(m_diagnostics->IsChecked());
		Layout();
	}

	void FitToScreen()
	{
		Fit();
		const auto display = wxDisplay::GetFromWindow(this);
		if (display != wxNOT_FOUND)
		{
			const auto area = wxDisplay(display).GetClientArea();
			const auto rect = GetRect();
			Move(std::max(area.x, std::min(rect.x, area.GetRight() - rect.width + 1)),
			     std::max(area.y, std::min(rect.y, area.GetBottom() - rect.height + 1)));
		}
	}

	void Tick(wxTimerEvent&)
	{
		using namespace HdrOutput;
		if (m_format != format.load() || m_activePeak != displayPeak.load() ||
		    m_diagnostics->IsEnabled() != (format != Format::SDR && canCapture))
		{
			RefreshPreview();
			FitToScreen();
		}
		if (m_diagnostics->IsChecked() && !request.load())
		{
			static uint64_t sequence = 0;
			if (latest.load())
				m_signal->UpdateSignal();
			request = ++sequence;
		}
	}

public:
	HdrSettingsDialog(wxWindow* parent, bool running)
		: wxDialog(parent, wxID_ANY, _("HDR (Vulkan)")), m_running(running)
	{
		const int gap = FromDIP(10);
		auto* root = new wxBoxSizer(wxVERTICAL);
		auto* body = new wxBoxSizer(wxVERTICAL);
		root->Add(body, 1, wxALL | wxEXPAND, FromDIP(16));
		m_enabled = new wxCheckBox(this, wxID_ANY, _("Enable HDR on next game launch"));
		m_enabled->SetValue(GetConfig().hdrEnabled);
		body->Add(m_enabled);
		m_plus = new wxCheckBox(this, wxID_ANY, _("HDR10+ Gaming (NVIDIA)"));
#ifdef _WIN32
		m_plusAvailable = GetConfig().graphic_api.GetValue() == GraphicAPI::kVulkan && HdrGaming::available(static_cast<HWND>(parent->GetHandle()));
		m_plus->SetValue(m_plusAvailable && GetConfig().hdr10PlusGaming);
		if (m_plusAvailable)
			m_monitorPeak = int(std::lround(HdrGaming::readPeak(MonitorFromWindow(static_cast<HWND>(parent->GetHandle()), MONITOR_DEFAULTTONULL))));
		body->Add(m_plus, 0, wxTOP, gap / 2);
#else
		m_plus->Hide();
#endif
		auto* hint = new wxStaticText(this, wxID_ANY, _("Use Vulkan and enable HDR in Windows. These settings apply to all games."));
		hint->Wrap(FromDIP(480));
		body->Add(hint, 0, wxTOP, gap / 2);
		body->Add(new wxStaticLine(this), 0, wxTOP | wxBOTTOM | wxEXPAND, gap);
		auto* grid = new wxFlexGridSizer(0, 3, gap / 2, gap);
		grid->AddGrowableCol(1);
		auto row = [&](const wxString& label, int low, int high, const wxString& sample) {
			grid->Add(new wxStaticText(this, wxID_ANY, label), 0, wxALIGN_CENTER_VERTICAL);
			auto* slider = new wxSlider(this, wxID_ANY, low, low, high);
			slider->SetName(label);
			slider->SetMinSize(FromDIP(wxSize(240, -1)));
			grid->Add(slider, 1, wxEXPAND);
			auto* text = new wxStaticText(this, wxID_ANY, sample, wxDefaultPosition, wxDefaultSize, wxALIGN_RIGHT | wxST_NO_AUTORESIZE);
			text->SetMinSize(text->GetBestSize() + FromDIP(wxSize(6, 0)));
			grid->Add(text, 0, wxALIGN_CENTER_VERTICAL | wxALIGN_RIGHT);
			return Row{slider, text};
		};
		m_peak = row(_("Peak brightness"), 200, 4000, wxString::Format(_("%d nits"), 10000));
		m_paper = row(_("Paper white"), 80, 500, wxString::Format(_("%d nits"), 500));
		m_midtones = row(_("Midtones"), -100, 100, wxString::Format(_("%s EV"), "+1.00"));
		m_contrast = row(_("Contrast"), 50, 150, wxString::Format(_("%d%%"), 150));
		m_vibrance = row(_("Vibrance"), 0, 200, wxString::Format(_("%d%%"), 200));
		m_botw = new wxCheckBox(this, wxID_ANY, _("BOTW: Recover highlight detail (experimental)"));
		SetValues(Saved());
		body->Add(grid, 0, wxEXPAND);
		m_peakHint = new wxStaticText(this, wxID_ANY, wxEmptyString);
		body->Add(m_peakHint, 0, wxTOP, gap / 2);
		auto* note = new wxStaticText(this, wxID_ANY, _("Midtones adjust 18% gray while keeping black and peak white fixed."));
		note->Wrap(FromDIP(480));
		body->Add(note, 0, wxTOP, gap / 2);
		body->Add(m_botw, 0, wxTOP, gap);
		auto* reset = new wxButton(this, wxID_RESET, _("Restore defaults"));
		body->Add(reset, 0, wxTOP | wxALIGN_RIGHT, gap);
		m_status = new wxStaticText(this, wxID_ANY, wxEmptyString);
		m_status->SetFont(m_status->GetFont().Bold());
		m_compare = new wxCheckBox(this, wxID_ANY, _("Preview saved settings (A/B)"));
		m_diagnostics = new wxCheckBox(this, wxID_ANY, _("Show signal luminance map and histogram"));
		m_signal = new HdrSignalPanel(this);
		for (wxWindow* item : std::array<wxWindow*, 3>{m_status, m_compare, m_diagnostics})
		{
			item->Show(running);
			body->Add(item, 0, wxTOP, gap);
		}
		body->Add(m_signal, 0, wxTOP | wxEXPAND, gap);
		if (running)
			body->SetMinSize(FromDIP(wxSize(480, -1)));
		auto* buttons = CreateSeparatedButtonSizer(wxOK | wxCANCEL);
		FindWindow(wxID_OK)->SetLabel(_("Save"));
		FindWindow(wxID_CANCEL)->SetLabel(_("Cancel"));
		body->Add(buttons, 0, wxEXPAND | wxTOP, gap);
		Bind(wxEVT_SLIDER, [this](wxCommandEvent& event) {
			if (event.GetEventObject() == m_peak.slider && !m_plus->IsChecked())
				m_manualPeak = m_peak.slider->GetValue();
			if (m_paper.slider->GetValue() > m_peak.slider->GetValue())
			{
				if (event.GetEventObject() == m_paper.slider && !m_plus->IsChecked())
					m_manualPeak = m_paper.slider->GetValue();
				else
					m_paper.slider->SetValue(m_peak.slider->GetValue());
			}
			RefreshPreview();
		});
		Bind(wxEVT_CHECKBOX, [this](wxCommandEvent& event) {
			if (event.GetEventObject() == m_plus && !m_plus->IsChecked() && m_paper.slider->GetValue() > m_manualPeak)
				m_paper.slider->SetValue(m_manualPeak);
			RefreshPreview();
			FitToScreen();
		});
		reset->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) {
			SetValues({});
			RefreshPreview();
		});
		Bind(wxEVT_BUTTON, [this](wxCommandEvent&) {
			if (m_comparing)
				return;
			auto before = Saved();
			bool enabled = GetConfig().hdrEnabled;
			bool oldPlus = GetConfig().hdr10PlusGaming;
			if (m_plusAvailable)
				GetConfig().hdr10PlusGaming = m_plus->IsChecked();
			Store(Values(), m_enabled->IsChecked());
			if (GetConfigHandle().Save())
				EndModal(wxID_OK);
			else
			{
				GetConfig().hdr10PlusGaming = oldPlus;
				Store(before, enabled);
				wxMessageBox(_("Could not save HDR settings."), _("HDR (Vulkan)"), wxOK | wxICON_ERROR, this);
			}
		}, wxID_OK);
		RefreshPreview();
		SetSizerAndFit(root);
		CentreOnParent();
		if (running)
		{
			Bind(wxEVT_TIMER, &HdrSettingsDialog::Tick, this);
			m_timer.Start(250);
		}
	}

	~HdrSettingsDialog() override
	{
		m_timer.Stop();
		HdrOutput::request = 0;
		HdrOutput::latest.store(nullptr);
		HdrOutput::preview.store(nullptr);
	}
};
