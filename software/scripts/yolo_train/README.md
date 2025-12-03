This folder is for the jupyter notebooks and scripts used to train the yolo model and convert it to .hef

conda-envs contains .yml files to install two conda environments. One for training the yolo model, and one for converting to hailo .hef

To install each environment, do:

`conda create -f yolo.yaml -n yolo` and `conda create -f hailo.yml -n hailo`

Convert onnx contains scripts and config files to conver .onnx model to .hef

All scripts were written to be ran in the same directory as image data