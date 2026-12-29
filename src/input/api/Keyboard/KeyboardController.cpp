#include <boost/container/small_vector.hpp>

#include "input/api/Keyboard/KeyboardController.h"
#include "WindowSystem.h"
#include "Cafe/CafeSystem.h"

KeyboardController::KeyboardController()
	: base_type("keyboard", "Keyboard")
{
	
}

std::string KeyboardController::get_button_name(uint64 button) const
{
	return WindowSystem::GetKeyCodeName(button);
}

ControllerState KeyboardController::raw_state()
{
	ControllerState result{};

	if (WindowSystem::GetWindowInfo().debugger_focused || CafeSystem::IsUSBKeyboardInUse())
		return result;

	boost::container::small_vector<uint32, 16> pressedKeys;
	WindowSystem::GetWindowInfo().iter_keystates([&pressedKeys](const std::pair<const uint32, bool>& keyState) { if (keyState.second) pressedKeys.emplace_back(keyState.first); });
	extern std::atomic<long long> botwTestUntil[128];
    const auto now=std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
    for (uint32 key : {'K','O','U','W','T','G'})
        if (botwTestUntil[key]>now && std::find(pressedKeys.begin(),pressedKeys.end(),key)==pressedKeys.end())
            pressedKeys.push_back(key);
    result.buttons.SetPressedButtons(pressedKeys);
	return result;
}
