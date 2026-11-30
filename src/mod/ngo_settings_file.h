#pragma once

// The settings file a new NGO player starts from: docs/configuration/example_community_patch_settings_de-x-ngo.toml,
// built into the mod. Written as the settings file when there is none yet, before the settings are first read, so
// the first start already uses the alliance's defaults. A file that exists is never touched.
bool CreateNgoSettingsFile();
