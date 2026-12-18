# cutreel-script, run as a script runs it: a render asked for, and input ended
# straight after.
#
# The tool reads stdin on a thread of its own and writes every line on its main
# one, so that a render's notifications come after the reply that started it
# and a script can wait for the last of them. None of that is in the library
# the core tests drive; this is the test of it.
#
#   cmake -DCUT=<cutreel-cut> -DSCRIPT=<cutreel-script> -DMEDIA=<a file>
#         -DWORK=<a folder to use> -P test_render.cmake

foreach(needed CUT SCRIPT MEDIA WORK)
    if(NOT DEFINED ${needed})
        message(FATAL_ERROR "test_render.cmake needs -D${needed}=...")
    endif()
endforeach()

file(REMOVE_RECURSE "${WORK}")
file(MAKE_DIRECTORY "${WORK}")
set(project "${WORK}/render.cutreel")

execute_process(COMMAND "${CUT}" "${project}" "${MEDIA}" RESULT_VARIABLE rc OUTPUT_QUIET)
if(NOT rc EQUAL 0)
    message(FATAL_ERROR "cutreel-cut could not make a project: ${rc}")
endif()

file(WRITE "${WORK}/describe.jsonl"
    "{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"project.describe\"}\n")
execute_process(COMMAND "${SCRIPT}" "${project}" INPUT_FILE "${WORK}/describe.jsonl"
    OUTPUT_VARIABLE described RESULT_VARIABLE rc)
if(NOT rc EQUAL 0)
    message(FATAL_ERROR "project.describe failed: ${described}")
endif()
string(JSON sequence GET "${described}" result activeSequence)
string(JSON rate GET "${described}" result sequences 0 rate)

# Ten frames, and nothing after: the tool has to wait for the render rather
# than end with input.
set(target "${WORK}/out.mov")
file(WRITE "${WORK}/render.jsonl"
    "{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"render.start\",\"params\":{"
    "\"sequence\":\"${sequence}\",\"path\":\"${target}\","
    "\"end\":{\"frames\":10,\"rate\":\"${rate}\"},\"audio\":false}}\n")
execute_process(COMMAND "${SCRIPT}" "${project}" INPUT_FILE "${WORK}/render.jsonl"
    OUTPUT_VARIABLE said ERROR_VARIABLE complained RESULT_VARIABLE rc)
if(NOT rc EQUAL 0)
    message(FATAL_ERROR "cutreel-script ended with ${rc}: ${said}${complained}")
endif()

string(REGEX MATCHALL "[^\n]+" lines "${said}")
list(LENGTH lines count)
if(count LESS 2)
    message(FATAL_ERROR "expected a reply and the render's notifications, got: ${said}")
endif()

list(GET lines 0 first)
string(JSON job ERROR_VARIABLE missing GET "${first}" result job)
if(missing)
    message(FATAL_ERROR "the first line was not render.start's reply: ${first}")
endif()

list(GET lines -1 last)
string(JSON method GET "${last}" method)
string(JSON state GET "${last}" params state)
string(JSON ended GET "${last}" params job)
string(JSON encoded GET "${last}" params framesEncoded)
if(NOT method STREQUAL "render.finished" OR NOT state STREQUAL "done" OR
   NOT ended STREQUAL job OR NOT encoded EQUAL 10)
    message(FATAL_ERROR "the last line did not say ${job} rendered ten frames: ${last}")
endif()

if(NOT EXISTS "${target}")
    message(FATAL_ERROR "the render said it was done, and ${target} is not there")
endif()
file(GLOB left RELATIVE "${WORK}" "${WORK}/*.mov")
if(NOT left STREQUAL "out.mov")
    message(FATAL_ERROR "the render left more than its file: ${left}")
endif()

file(REMOVE_RECURSE "${WORK}")
message(STATUS "cutreel-script rendered ${encoded} frames, and waited for them")
