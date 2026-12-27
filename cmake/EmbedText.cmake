# A text file as the initialiser of a C++ char array.
#
# Not a string literal, because MSVC refuses one longer than 16,380 bytes
# (C2026), and the attribution notice and the GPL's text are both longer than
# that. A raw literal split into pieces would do, except that a piece can end
# in the middle of a UTF-8 character, and the source file it is written into is
# then not UTF-8 at all. One '\xNN' a byte has neither problem, and a char array
# has no length limit worth the name.
#
# The array holds the file's bytes and nothing else: no terminator, so
# std::string_view{array, sizeof array} is the file.
function(zaro_text_as_chars out file)
    file(READ "${file}" hex HEX)
    string(LENGTH "${hex}" length)
    if(length EQUAL 0)
        message(FATAL_ERROR "${file} is empty, and an empty array is not C++")
    endif()
    set(result "")
    set(at 0)
    # Sixteen bytes a line, so the header can be read if anybody has to.
    while(at LESS length)
        string(SUBSTRING "${hex}" ${at} 32 piece)
        string(REGEX REPLACE "([0-9a-f][0-9a-f])" "'\\\\x\\1'," piece "${piece}")
        string(APPEND result "    ${piece}\n")
        math(EXPR at "${at} + 32")
    endwhile()
    set(${out} "${result}" PARENT_SCOPE)
endfunction()
