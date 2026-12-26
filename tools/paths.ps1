# Scripted ways into the game, for -Inputs of tools/scenarios.ps1 and MC3_INPUT: they skip the opening movies and count
# from when the menu, then the city, is there. They use the first profile, which must exist.
#   . ./tools/paths.ps1; ./tools/scenarios.ps1 -Inputs @{ drive = "$arcade city+4:right_trigger:5" } -Shots 40
$mainmenu = "menu+2:start menu+4:a menu+7:a"  # there at about 21 s
$career = "$mainmenu menu+11:a menu+13.5:a menu+16:a menu+18:a menu+20:a city+2:b"  # San Diego
$pick = "$mainmenu menu+10.5:dpad_down:0.1 menu+11.2:dpad_down:0.1 menu+12:a"  # Arcade's first page
$arcade = "$pick menu+14.5:a menu+17:a menu+19.5:a menu+22:a"  # a drive through the city offered first: San Diego
$rain = "$pick menu+14.5:a menu+16.7:dpad_down:0.1 menu+17.2:dpad_right:0.1 menu+17.6:dpad_right:0.1 menu+18:dpad_right:0.1 menu+19:a menu+21.5:a menu+24:a"  # the same in rain
$tokyo = "$mainmenu menu+10.5:dpad_down:0.1 menu+12:a menu+14.5:a menu+17:a menu+20:a menu+23:a menu+26:a menu+29:a menu+32:a"  # Tokyo Challenge, there at about 43 s
$race = "$pick menu+14.5:dpad_down:0.1 menu+15.3:dpad_right:0.1 menu+16.5:a menu+19:a menu+21.5:a menu+24:a menu+26.5:a menu+29:a"  # five rivals
