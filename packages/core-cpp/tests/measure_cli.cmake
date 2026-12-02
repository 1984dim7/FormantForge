# formant_measure used the way a person uses it: make a recording of the example bar (made 5% stiffer than its file says),
# compare it with the file, read the JSON and the picture, and check that a missing file is refused with a message.
#
#   cmake -DMEASURE=<formant_measure> -DSPEC=<specimen.json> -DWORK=<directory> -P measure_cli.cmake

file(MAKE_DIRECTORY "${WORK}")
file(REMOVE "${WORK}/cli.wav" "${WORK}/cli.json" "${WORK}/cli.svg")

execute_process(
    COMMAND "${MEASURE}" synth "${SPEC}" "${WORK}/cli.wav" --stiffness 1.05 --strike 0.4,0.5 --refine 1
    RESULT_VARIABLE rc OUTPUT_VARIABLE out ERROR_VARIABLE err)
if(NOT rc EQUAL 0)
    message(FATAL_ERROR "synth failed (${rc}): ${out} ${err}")
endif()
if(NOT EXISTS "${WORK}/cli.wav")
    message(FATAL_ERROR "synth wrote no file")
endif()

execute_process(
    COMMAND "${MEASURE}" compare "${WORK}/cli.wav" "${SPEC}" --strike 0.4,0.5 --refine 1
            --json "${WORK}/cli.json" --svg "${WORK}/cli.svg"
    RESULT_VARIABLE rc OUTPUT_VARIABLE out ERROR_VARIABLE err)
if(NOT rc EQUAL 0)
    message(FATAL_ERROR "compare failed (${rc}): ${out} ${err}")
endif()
foreach(needle "Whole-spectrum scale" "Modes matched with the model" "Young's modulus")
    string(FIND "${out}" "${needle}" pos)
    if(pos EQUAL -1)
        message(FATAL_ERROR "the report does not contain \"${needle}\":\n${out}")
    endif()
endforeach()

file(READ "${WORK}/cli.json" json)
string(JSON scale GET "${json}" scale)            # fails on invalid JSON
string(JSON matchCount LENGTH "${json}" matches)
string(JSON implied GET "${json}" impliedYoungsModulusGPa)
# sqrt(1.05) = 1.024695; E = 69 GPa x 1.05 = 72.45 GPa
if(NOT scale MATCHES "^1\\.024[6-7]")
    message(FATAL_ERROR "scale ${scale} is not sqrt(1.05) = 1.0247")
endif()
if(NOT implied MATCHES "^72\\.4")
    message(FATAL_ERROR "implied Young's modulus ${implied} is not 72.45 GPa")
endif()
if(matchCount LESS 6)
    message(FATAL_ERROR "only ${matchCount} modes were matched")
endif()
file(READ "${WORK}/cli.svg" svg)
string(FIND "${svg}" "<svg" svgPos)
if(svgPos EQUAL -1)
    message(FATAL_ERROR "no picture was written")
endif()

# analyze alone, and predict alone
execute_process(COMMAND "${MEASURE}" analyze "${WORK}/cli.wav" --json "${WORK}/analyze.json"
                RESULT_VARIABLE rc OUTPUT_VARIABLE out ERROR_VARIABLE err)
if(NOT rc EQUAL 0)
    message(FATAL_ERROR "analyze failed (${rc}): ${out} ${err}")
endif()
file(READ "${WORK}/analyze.json" aj)
string(JSON modeCount LENGTH "${aj}" modes)
if(modeCount LESS 6)
    message(FATAL_ERROR "analyze found only ${modeCount} peaks")
endif()
execute_process(COMMAND "${MEASURE}" predict "${SPEC}" --refine 1 --no-sensitivity --no-convergence
                RESULT_VARIABLE rc OUTPUT_VARIABLE out ERROR_VARIABLE err)
if(NOT rc EQUAL 0)
    message(FATAL_ERROR "predict failed (${rc}): ${out} ${err}")
endif()

# faulty input is refused with a message and a failing exit code
execute_process(COMMAND "${MEASURE}" compare "${WORK}/missing.wav" "${SPEC}"
                RESULT_VARIABLE rc OUTPUT_VARIABLE out ERROR_VARIABLE err)
if(rc EQUAL 0)
    message(FATAL_ERROR "a missing recording was accepted")
endif()
string(FIND "${err}" "error:" errPos)
if(errPos EQUAL -1)
    message(FATAL_ERROR "no message for a missing recording: ${err}")
endif()
file(WRITE "${WORK}/broken.json" "{ \"shape\": \"bar\", \"length_mm\": 300 \"width_mm\": 25 }")
execute_process(COMMAND "${MEASURE}" predict "${WORK}/broken.json"
                RESULT_VARIABLE rc OUTPUT_VARIABLE out ERROR_VARIABLE err)
if(rc EQUAL 0)
    message(FATAL_ERROR "a broken specimen file was accepted")
endif()
string(FIND "${err}" "line 1" linePos)
if(linePos EQUAL -1)
    message(FATAL_ERROR "the message for a broken specimen file does not say where: ${err}")
endif()

message(STATUS "formant_measure: synth, compare, analyze, predict and the error paths all behave (scale ${scale}, E ${implied} GPa, ${matchCount} modes)")
