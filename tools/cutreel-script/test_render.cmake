# cutreel-script, run as a script runs it: a render asked for, and input ended
# straight after.
#
# The tool reads stdin on a thread of its own and writes every line on its main
# one, so that a render's notifications come after the reply that started it
# and a script can wait for the last of them. None of that is in the library
# the core tests drive; this is the test of it.
#
#   cmake -DCUT=<cutreel-cut> -DSCRIPT=<cutreel-script> -DMEDIA=<a file>
#         -DWORK=<a folder to use> [-DSOUND=<a file with sound>] -P test_render.cmake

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

# Transparency, through the same renderer: asked of a movie that cannot hold
# it, the render fails naming the codec rather than writing it opaque.
file(WRITE "${WORK}/alpha.jsonl"
    "{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"render.start\",\"params\":{"
    "\"sequence\":\"${sequence}\",\"path\":\"${WORK}/clear.mp4\","
    "\"end\":{\"frames\":5,\"rate\":\"${rate}\"},\"audio\":false,\"alpha\":true}}\n")
execute_process(COMMAND "${SCRIPT}" "${project}" INPUT_FILE "${WORK}/alpha.jsonl"
    OUTPUT_VARIABLE said ERROR_VARIABLE complained RESULT_VARIABLE rc)
if(rc EQUAL 0 OR NOT said MATCHES "libx264")
    message(FATAL_ERROR "an MP4 asked for transparency was not refused by name: ${said}")
endif()
if(EXISTS "${WORK}/clear.mp4")
    message(FATAL_ERROR "the refused render left clear.mp4 behind")
endif()

# A depth, the same way: 16 bits asked of an MP4 reaches the encoder and is
# refused naming it. Had the depth not been handed on, this would have rendered
# at 8 bits and said nothing.
file(WRITE "${WORK}/deep.jsonl"
    "{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"render.start\",\"params\":{"
    "\"sequence\":\"${sequence}\",\"path\":\"${WORK}/deep.mp4\","
    "\"end\":{\"frames\":5,\"rate\":\"${rate}\"},\"audio\":false,\"bitDepth\":16}}\n")
execute_process(COMMAND "${SCRIPT}" "${project}" INPUT_FILE "${WORK}/deep.jsonl"
    OUTPUT_VARIABLE said ERROR_VARIABLE complained RESULT_VARIABLE rc)
if(rc EQUAL 0 OR NOT said MATCHES "libx264" OR NOT said MATCHES "16-bit")
    message(FATAL_ERROR "an MP4 asked for 16 bits was not refused by name: ${said}")
endif()
if(EXISTS "${WORK}/deep.mp4")
    message(FATAL_ERROR "the refused render left deep.mp4 behind")
endif()

# A stem, through the renderer the tool really hands a session: the sound of a
# file nobody has given a role is in the unassigned stem and in no other.
if(DEFINED SOUND)
    set(heard "${WORK}/sound.cutreel")
    execute_process(COMMAND "${CUT}" "${heard}" "${SOUND}" RESULT_VARIABLE rc OUTPUT_QUIET)
    if(NOT rc EQUAL 0)
        message(FATAL_ERROR "cutreel-cut could not make a project with sound: ${rc}")
    endif()
    execute_process(COMMAND "${SCRIPT}" "${heard}" INPUT_FILE "${WORK}/describe.jsonl"
        OUTPUT_VARIABLE described RESULT_VARIABLE rc)
    string(JSON soundSequence GET "${described}" result activeSequence)
    file(WRITE "${WORK}/stems.jsonl"
        "{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"render.start\",\"params\":{"
        "\"sequence\":\"${soundSequence}\",\"path\":\"${WORK}/music.wav\",\"role\":\"music\"}}\n"
        "{\"jsonrpc\":\"2.0\",\"id\":2,\"method\":\"render.start\",\"params\":{"
        "\"sequence\":\"${soundSequence}\",\"path\":\"${WORK}/unassigned.wav\","
        "\"role\":\"unassigned\"}}\n")
    execute_process(COMMAND "${SCRIPT}" "${heard}" INPUT_FILE "${WORK}/stems.jsonl"
        OUTPUT_VARIABLE said ERROR_VARIABLE complained RESULT_VARIABLE rc)
    if(NOT rc EQUAL 0)
        message(FATAL_ERROR "the stems did not render: ${said}${complained}")
    endif()
    # After its data chunk's id and size, a silent PCM file is nothing but zero
    # bytes. Found by name rather than assumed at 44: FFmpeg writes a LIST chunk
    # naming itself ahead of it.
    foreach(stem music unassigned)
        if(NOT EXISTS "${WORK}/${stem}.wav")
            message(FATAL_ERROR "the ${stem} stem was not written: ${said}")
        endif()
        file(READ "${WORK}/${stem}.wav" bytes HEX)
        string(FIND "${bytes}" "64617461" chunk)
        if(chunk LESS 0)
            message(FATAL_ERROR "the ${stem} stem has no data chunk")
        endif()
        math(EXPR first "${chunk} + 16")
        string(SUBSTRING "${bytes}" ${first} -1 samples)
        string(REGEX MATCH "[1-9a-f]" sounding "${samples}")
        set(${stem}Sounds "${sounding}")
    endforeach()
    if(musicSounds)
        message(FATAL_ERROR "the music stem has sound in it, and nothing here is music")
    endif()
    if(NOT unassignedSounds)
        message(FATAL_ERROR "the unassigned stem is silent, and all of the sound is unassigned")
    endif()
endif()

file(REMOVE_RECURSE "${WORK}")
message(STATUS "cutreel-script rendered ${encoded} frames, and waited for them")
