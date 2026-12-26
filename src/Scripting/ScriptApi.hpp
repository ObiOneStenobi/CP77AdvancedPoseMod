#pragma once

namespace APM::ScriptApi
{
// Registers the APM_* global native functions. Call from the RTTI post-register callback.
void Register();
// False if this game version lacks an address the registration needs (the SDK would close the game).
bool CanRegister();
} // namespace APM::ScriptApi
