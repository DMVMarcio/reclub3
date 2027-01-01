# From the recompiler's imports.def, the executable's way into the game code: for each function a jump through an address
# and, only where the jump is used (they share their fate in --gc-sections), a record of its name for who fills it in
# (runtime/linux/code_imports.cpp). Weak, for an override of the same name is the function. Not hidden, which the linker
# would pass on to that override; XbeLinux.cmake keeps the jumps out of what the executable exports, or the code would
# find them in the place of its own bodies.
BEGIN { print "    .intel_syntax noprefix" }
/^    [A-Za-z_0-9]+/ && $2 != "DATA" {
    printf "    .section .text.import.%s,\"ax\",@progbits\n    .weak %s\n    .type %s,@function\n", $1, $1, $1
    printf "%s:\n    jmp qword ptr [rip + .Lto%d]\n", $1, NR
    printf "    .section x86_imports,\"awo\",@progbits,.text.import.%s\n    .quad .Lname%d\n.Lto%d:\n    .quad 0\n", $1, NR, NR
    printf "    .section .rodata.import.%s,\"a\",@progbits\n.Lname%d:\n    .asciz \"%s\"\n", $1, NR, $3 ? $3 : $1
}
END { print "    .section .note.GNU-stack,\"\",@progbits" }
