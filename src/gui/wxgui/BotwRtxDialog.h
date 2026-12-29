#pragma once
#include "config/BotwRtxMode.h"
#include "wxHelper.h"
#include <wx/file.h>
#include <wx/radiobox.h>
#include <wx/spinctrl.h>
#include <wx/statline.h>
#include <vector>

namespace BotwRtxMode
{
    inline wxString CompatibilityNotice()
    {
        return _("RTX is confirmed only for Breath of the Wild (EU, v208). Other versions are unverified.");
    }

    class Dialog final : public wxDialog
    {
        // Filtering a list changes its indices, never the persisted mode IDs.
        template<class Mode>
        class ModeChoice final : public wxChoice
        {
            std::vector<Mode> values;
        public:
            explicit ModeChoice(wxWindow* parent) : wxChoice(parent, wxID_ANY) {}
            void reset() { Clear(); values.clear(); }
            void add(Mode value, const wxString& name, Mode current)
            {
                values.push_back(value);
                const int index = Append(name);
                if (value == current) SetSelection(index);
            }
            Mode selected() const
            {
                const int index = GetSelection();
                return index == wxNOT_FOUND ? Mode{} : values.at(index);
            }
        };

        wxRadioBox* quality;
        wxChoice *model, *targetMode;
        ModeChoice<unsigned>* frames;
        ModeChoice<Reflex>* reflex;
        wxCheckBox* mod;
        wxSpinCtrl* target;
        wxStaticText* hint;
        Reflex reflexPreference{};
        bool installed{};
        const std::string gpu = DeviceName();
        const bool ada = IsAda(gpu);

        static wxString modelNote()
        {
            std::ifstream last(ActiveSettings::GetUserDataPath("rtx-last-model.txt"));
            char preset{};
            if (last.get(preset) && preset >= 'J' && preset <= 'M')
            {
                const wchar_t name[] = {static_cast<wchar_t>(preset), 0};
                return wxString::Format(_("NVIDIA applied model %s in the last DLSS session. To choose a model here, turn off the model override in the NVIDIA App."), name);
            }
            return _("The NVIDIA App may override the selected model.");
        }

        void setFrameChoices(unsigned requested)
        {
            const unsigned limit = GenerationLimit(gpu, mod->GetValue());
            const unsigned current = LimitGeneration(requested, limit);
            frames->reset();
            frames->add(Off, _("Disabled"), current);
            if (limit > X2) frames->add(Dynamic, _("Dynamic"), current);
            for (unsigned i = X2; i <= limit; ++i)
                frames->add(i, wxString::Format(L"%u×", i), current);
        }

        void setHint(const wxString& text)
        {
            hint->SetLabel(text);
            hint->Wrap(FromDIP(500));
        }

        void update()
        {
            const bool enabled = quality->GetSelection() != 0;
            const bool fg = GenerationLimit(gpu, mod->GetValue()) >= X2;
            const auto generation = frames->selected();
            const bool generated = generation != Off;
            const bool dyn = generation == Dynamic;
            if (reflex->GetCount() != (generated ? 2u : 3u))
            {
                const auto current = EffectiveReflex(reflexPreference, generated);
                reflex->reset();
                if (!generated) reflex->add(Reflex::Off, _("Disabled"), current);
                reflex->add(Reflex::On, L"Reflex", current);
                reflex->add(Reflex::Boost, L"Reflex + Boost", current);
            }
            model->Enable(enabled);
            mod->Enable(enabled && ada && installed);
            frames->Enable(enabled && fg);
            reflex->Enable(enabled);
            targetMode->Enable(enabled && dyn);
            target->Show(targetMode->GetSelection() == 1);
            target->Enable(enabled && dyn);
            if (!enabled) setHint(_("Select DLAA or a DLSS mode to use Frame Generation or NVIDIA Reflex."));
            else if (!fg) setHint(_("Frame Generation requires a GeForce RTX 40 or 50 GPU."));
            else if (ada && !mod->GetValue()) setHint(_(L"On RTX 40, Dynamic and 3× to 6× require MFG Unlocker. Frame Generation enables Reflex. Boost is optional."));
            else if (ada && (dyn || generation > X2))
                setHint(dyn ? _(L"Cemu adjusts the multiplier based on base and target FPS. The mod follows this setting in “Follow game” mode.")
                            : _(L"Cemu applies the multiplier when the game starts. The mod follows this setting in “Follow game” mode."));
            else if (dyn) setHint(_("If Streamline does not support Dynamic MFG, Cemu adjusts the multiplier based on base and target FPS. Target FPS is not a cap."));
            else if (generated) setHint(_("Frame Generation requires Reflex. Enable Boost to keep GPU clock speeds high."));
            else setHint(_("Reflex reduces latency and is enabled during frame generation."));
            if (GetSizer()) Layout();
        }

        void save(wxCommandEvent&)
        {
            Settings s;
            s.mode = quality->GetSelection();
            s.model = model->GetSelection();
            s.generation = frames->selected();
            s.unlocker = mod->GetValue();
            s.reflex = reflexPreference;
            s.target = targetMode->GetSelection() == 0 ? 0 : target->GetValue();
            const auto data = s.serialize();
            wxTempFile file(wxHelper::FromPath(Path()));
            if (file.IsOpened() && file.Write(data.data(), data.size()) && file.Commit())
                EndModal(wxID_OK);
            else
                wxMessageBox(_("Could not save rtx-options.txt."), _("DLSS options"), wxOK | wxICON_ERROR, this);
        }

    public:
        explicit Dialog(wxWindow* parent) :
            wxDialog(parent, wxID_ANY, _("DLSS options"), wxDefaultPosition, wxDefaultSize)
        {
            auto s = Read(false);
            reflexPreference = s.reflex;
            std::error_code ec;
            installed = fs::is_regular_file(Runtime() / "MFGUnlocker.dll", ec);
            auto* root = new wxBoxSizer(wxVERTICAL);
            auto* body = new wxBoxSizer(wxVERTICAL);
            const int gap = FromDIP(10);
            root->Add(body, 1, wxEXPAND | wxALL, FromDIP(18));
            auto label = [&](const wxString& text) { return new wxStaticText(this, wxID_ANY, text); };
            auto* title = label(L"Breath of the Wild");
            title->SetFont(title->GetFont().Larger().Bold());
            body->Add(title);
            body->Add(label(L"Vulkan   ·   " + (gpu.empty() ? _("Unknown GPU") : wxString::FromUTF8(gpu))), 0, wxTOP, gap / 2);
            auto* compatibility = label(CompatibilityNotice());
            compatibility->Wrap(FromDIP(500));
            body->Add(compatibility, 0, wxTOP | wxEXPAND, gap / 2);
            const wxString modes[] = { _("No DLSS"), L"DLAA", _("Quality"), _("Balanced"), _("Performance"), _("Ultra Performance") };
            static_assert(std::size(modes) == std::size(Modes));
            quality = new wxRadioBox(this, wxID_ANY, _("Image mode"), wxDefaultPosition, wxDefaultSize,
                                     std::size(modes), modes, 3, wxRA_SPECIFY_COLS);
            quality->SetSelection(s.mode);
            body->Add(quality, 0, wxEXPAND | wxTOP, gap);
            auto row = [&](const wxString& text, wxWindow* field) {
                auto* line = new wxBoxSizer(wxHORIZONTAL);
                line->Add(label(text), 0, wxALIGN_CENTER_VERTICAL);
                line->AddStretchSpacer();
                field->SetMinSize(FromDIP(wxSize(238, -1)));
                line->Add(field);
                body->Add(line, 0, wxEXPAND | wxTOP, gap);
            };
            model = new wxChoice(this, wxID_ANY);
            model->Append(_("Automatic (NVIDIA)"));
            for (unsigned i = 1; i < std::size(Models); ++i)
                model->Append(wxString::FromUTF8(Models[i].data()));
            model->SetSelection(s.model);
            row(_("DLSS model"), model);
            auto* note = label(modelNote());
            note->Wrap(FromDIP(500));
            body->Add(note, 0, wxTOP, gap / 2);
            body->Add(new wxStaticLine(this), 0, wxEXPAND | wxTOP, gap + 4);
            auto* heading = label(_("Frame Generation"));
            heading->SetFont(heading->GetFont().Bold());
            body->Add(heading, 0, wxTOP, gap);
            mod = new wxCheckBox(this, wxID_ANY, installed ? _(L"MFG Unlocker for RTX 40 (experimental, up to 6×)") : _("MFGUnlocker.dll for RTX 40 is missing"));
            mod->SetValue(ada && installed && s.unlocker);
            mod->SetToolTip(_(L"Loads only in Dynamic or 3× to 6× modes. Backspace opens the mod menu. Restart Cemu to unload it."));
            body->Add(mod, 0, wxTOP, gap);
            mod->Show(ada);
            frames = new ModeChoice<unsigned>(this);
            setFrameChoices(s.generation);
            row(_("Frame Generation"), frames);
            auto* goal = new wxBoxSizer(wxHORIZONTAL);
            goal->Add(label(_("Dynamic target (FPS)")), 0, wxALIGN_CENTER_VERTICAL);
            goal->AddStretchSpacer();
            auto* fields = new wxBoxSizer(wxHORIZONTAL);
            fields->SetMinSize(FromDIP(wxSize(238, -1)));
            targetMode = new wxChoice(this, wxID_ANY);
            targetMode->Append(_("Monitor refresh rate"));
            targetMode->Append(_("Custom"));
            targetMode->SetSelection(s.target == 0 ? 0 : 1);
            fields->Add(targetMode, 1, wxALIGN_CENTER_VERTICAL);
            target = new wxSpinCtrl(this, wxID_ANY, wxEmptyString, wxDefaultPosition, wxDefaultSize,
                                    wxSP_ARROW_KEYS, 30, 1000, s.target ? s.target : 144);
            target->SetMinSize(FromDIP(wxSize(80, -1)));
            fields->Add(target, 0, wxALIGN_CENTER_VERTICAL | wxLEFT, gap);
            goal->Add(fields);
            body->Add(goal, 0, wxEXPAND | wxTOP, gap);
            reflex = new ModeChoice<Reflex>(this);
            reflex->SetToolTip(_("Boost keeps GPU clock speeds high and may increase power consumption."));
            row(L"NVIDIA Reflex", reflex);
            hint = label(L"");
            hint->SetMinSize(wxSize(FromDIP(500), hint->GetCharHeight() * 4));
            body->Add(hint, 0, wxTOP | wxEXPAND, gap);
            bool forced = false;
            for (auto key : {"CEMU_RTX_LAB", "CEMU_RTX_PRESENT", "CEMU_RTX_MODEL", "CEMU_RTX_TARGET", "CEMU_RTX_MFG"})
                if (auto v = std::getenv(key); v && *v) forced = true;
            if (forced) body->Add(label(_("Launcher settings take precedence for this session.")), 0, wxBOTTOM, gap);
            auto* buttons = CreateSeparatedButtonSizer(wxOK | wxCANCEL);
            FindWindow(wxID_OK)->SetLabel(_("Save"));
            FindWindow(wxID_CANCEL)->SetLabel(_("Cancel"));
            body->Add(buttons, 0, wxEXPAND);
            update();
            Bind(wxEVT_RADIOBOX, [this](wxCommandEvent&) { update(); });
            Bind(wxEVT_CHOICE, [this](wxCommandEvent& e) {
                if (e.GetEventObject() == reflex) reflexPreference = reflex->selected();
                update();
            });
            Bind(wxEVT_CHECKBOX, [this](wxCommandEvent& e) {
                if (e.GetEventObject() == mod) setFrameChoices(frames->selected());
                update();
            });
            Bind(wxEVT_BUTTON, &Dialog::save, this, wxID_OK);
            SetSizerAndFit(root);
            CentreOnParent();
        }
    };
}
