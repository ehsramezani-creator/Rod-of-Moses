cmake_minimum_required(VERSION 3.25)

# Canonical repository entry point for the v3.1 application build.
# Stage ownership and target composition remain unchanged in this first step.
project(RodOfMosesV31 VERSION 3.1.0 LANGUAGES CXX)

add_subdirectory(stages/s01-inputsource)
