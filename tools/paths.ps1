# Scripted ways into the game, for -Inputs of tools/scenarios.ps1 and MC3_INPUT: they skip the opening movies and hurry
# through the menus, pressing what each screen needs once it is in front (src/input/script.h). They use the first profile,
# which must exist. The city is there about 15 s after the start; add steps from then on, as "city+4:right_trigger:5".
#   . ./tools/paths.ps1; ./tools/scenarios.ps1 -Inputs @{ drive = "$arcade city+4:right_trigger:5" } -Shots 22
$signin = "@41:start @40:a @37:a"  # the title, the profiles, their loading
$mainmenu = "$signin menu+0:a:0.01"  # stops at the main menu, screen 20
$career = "$signin @20:a @28:a"  # San Diego
$start = "@26:a @27:a"
$arcade = "$signin @20:dpad_down,dpad_down,a @25:a $start"  # a drive through the city offered first: San Diego
$rain = "$signin @20:dpad_down,dpad_down,a @25:a @26:dpad_down,dpad_right,dpad_right,dpad_right,a @27:a"  # the same in rain
$tokyo = "$signin @20:dpad_down,a @28:a"  # Tokyo Challenge
$race = "$signin @20:dpad_down,dpad_down,a @25:dpad_down,dpad_right,a $start"  # five rivals
$systemLink = "$signin @20:dpad_down,dpad_down,dpad_down,a @30:dpad_down,a"
$cruiseHost = "$systemLink @32:a @45:a @46:a @47:a"  # default Cruise settings, then wait in the lobby
$cruiseGuest = "$systemLink @32:dpad_down,a @39:x,a"  # refresh, then join the first room
