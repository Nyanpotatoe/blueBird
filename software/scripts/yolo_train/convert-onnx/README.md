All files in here must be ran with hailo conda environment.

To convert to .hef, hailomz requires calibration data. gen_calib_data.ipynb when ran inside same directory as your data.yml file will go through all images, and create a folder with 1024 randomly selected images.

The yolov8s.yaml file passed to hailomz is a config file created by Hailo to properly configure the file. It is taken from the hailo-model-zoo repo, swap it out with desired network size.

The yolov8s.alls file is another config file for a different step of the conversion, same goes for it, swap it out for a different one from the hailo-model-zoo repo for a different network size. The optimization step is extremely gpu memory hungry, which kept making me run out of it when trying to run the file.

To fix this, the line "model_optimization_flavor(optimization_level=2, batch_size=2)" was added to the .alls file. Modify batch size according to gpu capabilities. 